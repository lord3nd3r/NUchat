// ── CPython embedding ──
// Python.h must be included FIRST, before any Qt headers, because Python's
// object.h uses "slots" as a struct member which conflicts with Qt's macro.
// On Windows, define NOMINMAX and WIN32_LEAN_AND_MEAN before any Windows header
// (Python.h pulls in windows.h) to prevent min/max macro conflicts with Qt/STL.
#if defined(_WIN32) || defined(Q_OS_WIN)
#  ifndef NOMINMAX
#    define NOMINMAX
#  endif
#  ifndef WIN32_LEAN_AND_MEAN
#    define WIN32_LEAN_AND_MEAN
#  endif
#endif
#define PY_SSIZE_T_CLEAN
#undef slots
#include <Python.h>
#define slots Q_SLOTS

#include <string>  // std::wstring (needed for Py_SetPythonHome on Windows)

#include "PythonScriptEngine.h"
#include "HookOrder.h"
#include "IRCConnectionManager.h"
#include "IrcConnection.h"
#include "IrcLineParse.h"
#include "MessageModel.h"
#include "ScriptEat.h"
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QDebug>
#include <QStandardPaths>
#include <QCoreApplication>
#include <QDesktopServices>
#include <QUrl>

PythonScriptEngine *PythonScriptEngine::s_instance = nullptr;

// ──────────────────────────────────────────────────────────────
//  HexChat eat constants
// ──────────────────────────────────────────────────────────────
static constexpr int EAT_NONE = NUCHAT_EAT_NONE;
static constexpr int EAT_HEXCHAT = NUCHAT_EAT_HEXCHAT;
static constexpr int EAT_PLUGIN = NUCHAT_EAT_PLUGIN;
static constexpr int EAT_ALL = NUCHAT_EAT_ALL;

static void releaseTimer(QTimer *&timer) {
    if (!timer)
        return;
    QTimer *t = timer;
    timer = nullptr;
    t->stop();
    t->disconnect();
    // Never delete a QTimer from inside its own timeout handler.
    t->deleteLater();
}

// Priority constants
static constexpr int PRI_HIGHEST = 127;
static constexpr int PRI_HIGH    = 64;
static constexpr int PRI_NORM    = 0;
static constexpr int PRI_LOW     = -64;
static constexpr int PRI_LOWEST  = -128;

// ──────────────────────────────────────────────────────────────
//  Helper: call a Python callable safely
// ──────────────────────────────────────────────────────────────
static int callPyHook(PyObject *cb, PyObject *word, PyObject *word_eol, PyObject *userdata)
{
    if (!cb || !PyCallable_Check(cb)) return EAT_NONE;

    // Always pass 3 arguments (word, word_eol, userdata) for HexChat compatibility
    // Even when userdata is None, scripts may expect it as the 3rd argument
    if (!userdata) {
        userdata = Py_None;
    }
    PyObject *args = PyTuple_Pack(3, word, word_eol, userdata);
    
    PyObject *result = PyObject_CallObject(cb, args);
    Py_XDECREF(args);

    int ret = EAT_NONE;
    if (result) {
        if (PyLong_Check(result))
            ret = (int)PyLong_AsLong(result);
        Py_DECREF(result);
    } else {
        PyErr_Print();
    }
    return ret;
}

// Build word and word_eol Python lists from QStringList
static void buildWordLists(const QStringList &parts, PyObject **outWord, PyObject **outWordEol)
{
    // HexChat word arrays are 1-indexed with empty [0]
    int n = parts.size();
    PyObject *word = PyList_New(n + 1);
    PyObject *word_eol = PyList_New(n + 1);

    PyList_SetItem(word, 0, PyUnicode_FromString(""));
    PyList_SetItem(word_eol, 0, PyUnicode_FromString(""));

    for (int i = 0; i < n; ++i) {
        PyList_SetItem(word, i + 1, PyUnicode_FromString(parts[i].toUtf8().constData()));
        // word_eol[i+1] = parts[i..end].join(' ')
        QStringList tail = parts.mid(i);
        PyList_SetItem(word_eol, i + 1, PyUnicode_FromString(tail.join(' ').toUtf8().constData()));
    }

    *outWord = word;
    *outWordEol = word_eol;
}

// ──────────────────────────────────────────────────────────────
//  hexchat Python module C functions
// ──────────────────────────────────────────────────────────────

static PyObject *py_hexchat_command(PyObject * /*self*/, PyObject *args)
{
    const char *cmd;
    if (!PyArg_ParseTuple(args, "s", &cmd)) return nullptr;
    if (PythonScriptEngine::instance())
        PythonScriptEngine::instance()->command(QString::fromUtf8(cmd));
    Py_RETURN_NONE;
}

static PyObject *py_hexchat_prnt(PyObject * /*self*/, PyObject *args)
{
    const char *text;
    if (!PyArg_ParseTuple(args, "s", &text)) return nullptr;
    if (PythonScriptEngine::instance())
        PythonScriptEngine::instance()->prnt(QString::fromUtf8(text));
    Py_RETURN_NONE;
}

static PyObject *py_hexchat_emit_print(PyObject * /*self*/, PyObject *args)
{
    // emit_print(event, *args) — we just print the args for now
    Py_ssize_t n = PyTuple_Size(args);
    if (n < 1) Py_RETURN_NONE;
    PyObject *ev = PyTuple_GetItem(args, 0);
    Q_UNUSED(ev);
    // Concatenate remaining args
    QString text;
    for (Py_ssize_t i = 1; i < n; ++i) {
        PyObject *a = PyTuple_GetItem(args, i);
        const char *s = PyUnicode_AsUTF8(a);
        if (s) { if (!text.isEmpty()) text += ' '; text += QString::fromUtf8(s); }
    }
    if (PythonScriptEngine::instance())
        PythonScriptEngine::instance()->prnt(text);
    Py_RETURN_NONE;
}

static PyObject *py_hexchat_get_info(PyObject * /*self*/, PyObject *args)
{
    const char *id;
    if (!PyArg_ParseTuple(args, "s", &id)) return nullptr;
    if (PythonScriptEngine::instance()) {
        QString val = PythonScriptEngine::instance()->getInfo(QString::fromUtf8(id));
        if (!val.isNull())
            return PyUnicode_FromString(val.toUtf8().constData());
    }
    Py_RETURN_NONE;
}

static PyObject *py_hexchat_hook_command(PyObject * /*self*/, PyObject *args, PyObject *kwargs)
{
    const char *name;
    PyObject *callback;
    PyObject *userdata = Py_None;
    int priority = PRI_NORM;
    const char *help = nullptr;

    static const char *kwlist[] = {"name", "callback", "userdata", "priority", "help", nullptr};
    if (!PyArg_ParseTupleAndKeywords(args, kwargs, "sO|Ois",
            const_cast<char**>(kwlist), &name, &callback, &userdata, &priority, &help))
        return nullptr;

    if (!PyCallable_Check(callback)) {
        PyErr_SetString(PyExc_TypeError, "callback must be callable");
        return nullptr;
    }

    if (PythonScriptEngine::instance()) {
        Py_INCREF(callback);
        Py_INCREF(userdata);
        int id = PythonScriptEngine::instance()->hookCommand(
            QString::fromUtf8(name).toUpper(), (void*)callback, (void*)userdata, priority);
        return PyLong_FromLong(id);
    }
    Py_RETURN_NONE;
}

static PyObject *py_hexchat_hook_server(PyObject * /*self*/, PyObject *args, PyObject *kwargs)
{
    const char *name;
    PyObject *callback;
    PyObject *userdata = Py_None;
    int priority = PRI_NORM;

    static const char *kwlist[] = {"name", "callback", "userdata", "priority", nullptr};
    if (!PyArg_ParseTupleAndKeywords(args, kwargs, "sO|Oi",
            const_cast<char**>(kwlist), &name, &callback, &userdata, &priority))
        return nullptr;

    if (!PyCallable_Check(callback)) {
        PyErr_SetString(PyExc_TypeError, "callback must be callable");
        return nullptr;
    }

    if (PythonScriptEngine::instance()) {
        Py_INCREF(callback);
        Py_INCREF(userdata);
        int id = PythonScriptEngine::instance()->hookServer(
            QString::fromUtf8(name).toUpper(), (void*)callback, (void*)userdata, priority);
        return PyLong_FromLong(id);
    }
    Py_RETURN_NONE;
}

static PyObject *py_hexchat_hook_print(PyObject * /*self*/, PyObject *args, PyObject *kwargs)
{
    const char *name;
    PyObject *callback;
    PyObject *userdata = Py_None;
    int priority = PRI_NORM;

    static const char *kwlist[] = {"name", "callback", "userdata", "priority", nullptr};
    if (!PyArg_ParseTupleAndKeywords(args, kwargs, "sO|Oi",
            const_cast<char**>(kwlist), &name, &callback, &userdata, &priority))
        return nullptr;

    if (!PyCallable_Check(callback)) {
        PyErr_SetString(PyExc_TypeError, "callback must be callable");
        return nullptr;
    }

    if (PythonScriptEngine::instance()) {
        Py_INCREF(callback);
        Py_INCREF(userdata);
        int id = PythonScriptEngine::instance()->hookPrint(
            QString::fromUtf8(name), (void*)callback, (void*)userdata, priority);
        return PyLong_FromLong(id);
    }
    Py_RETURN_NONE;
}

static PyObject *py_hexchat_hook_timer(PyObject * /*self*/, PyObject *args, PyObject *kwargs)
{
    int timeout;
    PyObject *callback;
    PyObject *userdata = Py_None;

    static const char *kwlist[] = {"timeout", "callback", "userdata", nullptr};
    if (!PyArg_ParseTupleAndKeywords(args, kwargs, "iO|O",
            const_cast<char**>(kwlist), &timeout, &callback, &userdata))
        return nullptr;

    if (!PyCallable_Check(callback)) {
        PyErr_SetString(PyExc_TypeError, "callback must be callable");
        return nullptr;
    }

    if (PythonScriptEngine::instance()) {
        Py_INCREF(callback);
        Py_INCREF(userdata);
        int id = PythonScriptEngine::instance()->hookTimer(timeout, (void*)callback, (void*)userdata);
        return PyLong_FromLong(id);
    }
    Py_RETURN_NONE;
}

static PyObject *py_hexchat_unhook(PyObject * /*self*/, PyObject *args)
{
    int hookId;
    if (!PyArg_ParseTuple(args, "i", &hookId)) return nullptr;
    if (PythonScriptEngine::instance())
        PythonScriptEngine::instance()->unhook(hookId);
    Py_RETURN_NONE;
}

static PyObject *py_hexchat_nickcmp(PyObject * /*self*/, PyObject *args)
{
    const char *a, *b;
    if (!PyArg_ParseTuple(args, "ss", &a, &b)) return nullptr;
    // IRC nick comparison per the CASEMAPPING default (rfc1459).
    return PyLong_FromLong(ircCompare(QString::fromUtf8(a), QString::fromUtf8(b),
                                      IrcCaseMapping::Rfc1459));
}

static PyObject *py_hexchat_get_list(PyObject * /*self*/, PyObject *args)
{
    const char *name;
    if (!PyArg_ParseTuple(args, "s", &name)) return nullptr;
    // Stub: return empty list for now; extend later
    return PyList_New(0);
}

static PyObject *py_hexchat_get_context(PyObject * /*self*/, PyObject * /*args*/)
{
    // Return a stub context (just an integer sentinel)
    return PyLong_FromLong(1);
}

static PyObject *py_hexchat_find_context(PyObject * /*self*/, PyObject *args, PyObject *kwargs)
{
    const char *server = nullptr, *channel = nullptr;
    static const char *kwlist[] = {"server", "channel", nullptr};
    if (!PyArg_ParseTupleAndKeywords(args, kwargs, "|zz",
            const_cast<char**>(kwlist), &server, &channel))
        return nullptr;
    // Stub context
    return PyLong_FromLong(1);
}

static PyObject *py_hexchat_set_context(PyObject * /*self*/, PyObject *args)
{
    Q_UNUSED(args);
    // Stub — always succeed
    return PyLong_FromLong(1);
}

static PyObject *py_hexchat_get_prefs(PyObject * /*self*/, PyObject *args)
{
    const char *name;
    if (!PyArg_ParseTuple(args, "s", &name)) return nullptr;
    // Return None for unknown prefs
    Py_RETURN_NONE;
}

static PyObject *py_hexchat_hook_unload(PyObject * /*self*/, PyObject *args)
{
    PyObject *callback;
    PyObject *userdata = Py_None;

    if (!PyArg_ParseTuple(args, "O|O", &callback, &userdata))
        return nullptr;

    if (!PyCallable_Check(callback)) {
        PyErr_SetString(PyExc_TypeError, "callback must be callable");
        return nullptr;
    }

    if (PythonScriptEngine::instance()) {
        Py_INCREF(callback);
        Py_INCREF(userdata);
        int id = PythonScriptEngine::instance()->hookUnload((void*)callback, (void*)userdata);
        return PyLong_FromLong(id);
    }
    Py_RETURN_NONE;
}

// ──────────────────────────────────────────────────────────────
//  hexchat module definition
// ──────────────────────────────────────────────────────────────

// CPython's documented idiom for METH_KEYWORDS handlers: cast through
// void(*)(void) so the compiler doesn't warn about incompatible
// function-pointer types (the interpreter calls them with the right ABI).
template <typename F>
static PyCFunction pyCFunctionCast(F f) {
    return reinterpret_cast<PyCFunction>(reinterpret_cast<void (*)(void)>(f));
}

static PyMethodDef hexchat_methods[] = {
    {"command",       py_hexchat_command,       METH_VARARGS, "Execute an IRC command"},
    {"prnt",          py_hexchat_prnt,          METH_VARARGS, "Print text to the chat window"},
    {"emit_print",    py_hexchat_emit_print,    METH_VARARGS, "Emit a print event"},
    {"get_info",      py_hexchat_get_info,      METH_VARARGS, "Get info by name"},
    {"hook_command",  pyCFunctionCast(py_hexchat_hook_command),  METH_VARARGS | METH_KEYWORDS, "Hook a command"},
    {"hook_server",   pyCFunctionCast(py_hexchat_hook_server),   METH_VARARGS | METH_KEYWORDS, "Hook a server event"},
    {"hook_print",    pyCFunctionCast(py_hexchat_hook_print),    METH_VARARGS | METH_KEYWORDS, "Hook a print event"},
    {"hook_timer",    pyCFunctionCast(py_hexchat_hook_timer),    METH_VARARGS | METH_KEYWORDS, "Hook a timer"},
    {"unhook",        py_hexchat_unhook,        METH_VARARGS, "Remove a hook"},
    {"nickcmp",       py_hexchat_nickcmp,       METH_VARARGS, "Compare nicks (IRC-aware)"},
    {"get_list",      py_hexchat_get_list,      METH_VARARGS, "Get list"},
    {"get_context",   py_hexchat_get_context,   METH_NOARGS,  "Get current context"},
    {"find_context",  pyCFunctionCast(py_hexchat_find_context),  METH_VARARGS | METH_KEYWORDS, "Find a context"},
    {"set_context",   py_hexchat_set_context,   METH_VARARGS, "Set current context"},
    {"get_prefs",     py_hexchat_get_prefs,     METH_VARARGS, "Get preference value"},
    {"hook_unload",   py_hexchat_hook_unload,   METH_VARARGS, "Hook script unload event"},
    {nullptr, nullptr, 0, nullptr}
};

static struct PyModuleDef hexchat_module = {
    PyModuleDef_HEAD_INIT,
    "hexchat",
    "HexChat-compatible IRC scripting API for NUchat",
    -1,
    hexchat_methods,
    nullptr,  // m_slots
    nullptr,  // m_traverse
    nullptr,  // m_clear
    nullptr   // m_free
};

static PyObject *PyInit_hexchat(void)
{
    PyObject *m = PyModule_Create(&hexchat_module);
    if (!m) return nullptr;

    // Constants — mirroring HexChat's Python interface
    PyModule_AddIntConstant(m, "EAT_NONE",    EAT_NONE);
    PyModule_AddIntConstant(m, "EAT_HEXCHAT", EAT_HEXCHAT);
    PyModule_AddIntConstant(m, "EAT_XCHAT",   EAT_HEXCHAT);  // compat alias
    PyModule_AddIntConstant(m, "EAT_PLUGIN",  EAT_PLUGIN);
    PyModule_AddIntConstant(m, "EAT_ALL",     EAT_ALL);

    PyModule_AddIntConstant(m, "PRI_HIGHEST", PRI_HIGHEST);
    PyModule_AddIntConstant(m, "PRI_HIGH",    PRI_HIGH);
    PyModule_AddIntConstant(m, "PRI_NORM",    PRI_NORM);
    PyModule_AddIntConstant(m, "PRI_LOW",     PRI_LOW);
    PyModule_AddIntConstant(m, "PRI_LOWEST",  PRI_LOWEST);

    return m;
}

// Also register as "xchat" for legacy script compat
static struct PyModuleDef xchat_module = {
    PyModuleDef_HEAD_INIT,
    "xchat",
    "Legacy XChat-compatible scripting API (alias for hexchat)",
    -1,
    hexchat_methods,
    nullptr,  // m_slots
    nullptr,  // m_traverse
    nullptr,  // m_clear
    nullptr   // m_free
};

static PyObject *PyInit_xchat(void)
{
    PyObject *m = PyModule_Create(&xchat_module);
    if (!m) return nullptr;
    PyModule_AddIntConstant(m, "EAT_NONE",    EAT_NONE);
    PyModule_AddIntConstant(m, "EAT_HEXCHAT", EAT_HEXCHAT);
    PyModule_AddIntConstant(m, "EAT_XCHAT",   EAT_HEXCHAT);
    PyModule_AddIntConstant(m, "EAT_PLUGIN",  EAT_PLUGIN);
    PyModule_AddIntConstant(m, "EAT_ALL",     EAT_ALL);
    PyModule_AddIntConstant(m, "PRI_HIGHEST", PRI_HIGHEST);
    PyModule_AddIntConstant(m, "PRI_HIGH",    PRI_HIGH);
    PyModule_AddIntConstant(m, "PRI_NORM",    PRI_NORM);
    PyModule_AddIntConstant(m, "PRI_LOW",     PRI_LOW);
    PyModule_AddIntConstant(m, "PRI_LOWEST",  PRI_LOWEST);
    return m;
}


// ──────────────────────────────────────────────────────────────
//  PythonScriptEngine implementation
// ──────────────────────────────────────────────────────────────

PythonScriptEngine::PythonScriptEngine(IRCConnectionManager *mgr, QObject *parent)
    : QObject(parent), m_mgr(mgr)
{
    s_instance = this;
}

PythonScriptEngine::~PythonScriptEngine()
{
    shutdownPython();
    s_instance = nullptr;
}

PythonScriptEngine *PythonScriptEngine::instance()
{
    return s_instance;
}

void PythonScriptEngine::initPython()
{
    if (m_pyInited || m_pyInitFailed) return;

    // A second engine (tests, or a reload of the process) must not call
    // PyImport_AppendInittab after the interpreter is up — that aborts.
    if (Py_IsInitialized()) {
        m_pyInited = true;
        qDebug() << "[PythonScriptEngine] Reusing existing Python interpreter";
        return;
    }

    // Register our built-in modules before Py_Initialize
    PyImport_AppendInittab("hexchat", &PyInit_hexchat);
    PyImport_AppendInittab("xchat",   &PyInit_xchat);

#if defined(Q_OS_WIN)
    // On Windows, look for a bundled "python" folder next to the executable.
    // This allows shipping an embeddable Python distribution alongside NUchat
    // without requiring a system-wide Python install.
    QString bundledPython = QCoreApplication::applicationDirPath() + "/python";
    if (QDir(bundledPython).exists()) {
        static std::wstring home = bundledPython.toStdWString();
        Py_SetPythonHome(home.c_str());
        qDebug() << "[PythonScriptEngine] Using bundled Python at:" << bundledPython;
    }

    // Pre-flight check: Py_Initialize() calls Py_FatalError → abort() if it
    // cannot locate the Python standard library.  On a machine without Python
    // installed (and no bundled distribution) this would kill the entire app
    // silently (WIN32 subsystem = no console).  Guard against it by verifying
    // that Python can actually resolve a home/prefix path before we try to
    // initialise the interpreter.
    {
        PyConfig config;
        PyConfig_InitPythonConfig(&config);
        PyStatus status = Py_InitializeFromConfig(&config);
        if (PyStatus_Exception(status)) {
            qWarning() << "[PythonScriptEngine] Python init failed:"
                       << (status.err_msg ? status.err_msg : "unknown error")
                       << "— Python scripting disabled.";
            PyConfig_Clear(&config);
            m_pyInitFailed = true;
            return;
        }
        PyConfig_Clear(&config);
    }
#else
    Py_Initialize();
#endif

    m_pyInited = true;
    qDebug() << "[PythonScriptEngine] Python" << Py_GetVersion() << "initialized";
}

void PythonScriptEngine::shutdownPython()
{
    if (!m_pyInited) return;

    // Fire unload hooks
    for (auto &hook : m_hooks) {
        if (hook.type == PyHook::Unload && hook.pyCallback) {
            PyObject *ud = hook.pyUserdata ? (PyObject*)hook.pyUserdata : Py_None;
            PyObject *args = PyTuple_Pack(1, ud);
            PyObject *result = PyObject_CallObject((PyObject*)hook.pyCallback, args);
            Py_XDECREF(args);
            if (result) {
                Py_DECREF(result);
            } else {
                PyErr_Print();
            }
        }
    }

    // Clean up hooks
    for (auto &hook : m_hooks) {
        releaseTimer(hook.timer);
        Py_XDECREF((PyObject*)hook.pyCallback);
        Py_XDECREF((PyObject*)hook.pyUserdata);
    }
    m_hooks.clear();

    // Don't call Py_Finalize - it can cause crashes during app shutdown
    m_pyInited = false;
}

void PythonScriptEngine::loadScripts(const QString &directory)
{
    m_directory = directory;

    // Ensure the scripts directory exists
    QDir dir(directory);
    if (!dir.exists()) {
        dir.mkpath(".");
        qDebug() << "[PythonScriptEngine] Created scripts dir:" << directory;
    }

    initPython();

    // If Python init failed (e.g. no stdlib on Windows), skip loading scripts.
    if (!m_pyInited) return;

    // Add scripts directory to Python's sys.path
    QString addPath = QStringLiteral(
        "import sys\n"
        "script_dir = '%1'\n"
        "if script_dir not in sys.path:\n"
        "    sys.path.insert(0, script_dir)\n"
    ).arg(directory);
    PyRun_SimpleString(addPath.toUtf8().constData());

    // Set up file watcher for hot reload
    m_watcher = new QFileSystemWatcher(this);
    m_watcher->addPath(directory);
    connect(m_watcher, &QFileSystemWatcher::fileChanged, this, &PythonScriptEngine::onFileChanged);

    // Load all *.py files
    int loaded = 0;
    for (const QString &file : dir.entryList({"*.py"}, QDir::Files)) {
        loadSingleScript(dir.filePath(file));
        loaded++;
    }

    qDebug() << "[PythonScriptEngine] Loaded" << loaded << "Python scripts from" << directory;
}

void PythonScriptEngine::loadSingleScript(const QString &path)
{
    QFile f(path);
    if (!f.open(QIODevice::ReadOnly)) {
        qWarning() << "[PythonScriptEngine] Cannot open:" << path;
        return;
    }

    QByteArray code = f.readAll();
    f.close();

    QString filename = QFileInfo(path).fileName();
    qDebug() << "[PythonScriptEngine] Loading:" << filename;

    // Compile and run
    PyObject *compiled = Py_CompileString(code.constData(), filename.toUtf8().constData(), Py_file_input);
    if (!compiled) {
        PyErr_Print();
        return;
    }

    PyObject *mainModule = PyImport_AddModule("__main__");
    PyObject *globalDict = PyModule_GetDict(mainModule);

    // Create script-specific namespace inheriting from __main__
    PyObject *localDict = PyDict_Copy(globalDict);
    PyDict_SetItemString(localDict, "__file__", PyUnicode_FromString(path.toUtf8().constData()));
    PyDict_SetItemString(localDict, "__name__", PyUnicode_FromString(filename.toUtf8().constData()));

    PyObject *result = PyEval_EvalCode(compiled, localDict, localDict);
    if (!result) {
        PyErr_Print();
    } else {
        // Extract module info
        QString info;
        PyObject *pyName = PyDict_GetItemString(localDict, "__module_name__");
        PyObject *pyVer  = PyDict_GetItemString(localDict, "__module_version__");
        PyObject *pyDesc = PyDict_GetItemString(localDict, "__module_description__");
        if (pyName && PyUnicode_Check(pyName))
            info += QString::fromUtf8(PyUnicode_AsUTF8(pyName));
        if (pyVer && PyUnicode_Check(pyVer))
            info += " v" + QString::fromUtf8(PyUnicode_AsUTF8(pyVer));
        if (pyDesc && PyUnicode_Check(pyDesc))
            info += " — " + QString::fromUtf8(PyUnicode_AsUTF8(pyDesc));
        if (info.isEmpty()) info = filename;
        m_scriptInfo[filename] = info;
    }
    Py_XDECREF(result);
    Py_DECREF(localDict);
    Py_DECREF(compiled);

    // Track loaded script
    m_scriptPaths[filename] = QFileInfo(path).absoluteFilePath();
    if (!m_loadedScripts.contains(filename)) {
        m_loadedScripts.append(filename);
        emit loadedScriptsChanged();
    }

    // Watch for changes
    if (m_watcher && !m_watcher->files().contains(path))
        m_watcher->addPath(path);
}

void PythonScriptEngine::onFileChanged(const QString &path)
{
    if (!path.endsWith(".py")) return;
    qDebug() << "[PythonScriptEngine] Reloading changed script:" << path;
    loadSingleScript(path);
    // Re-add to watcher (some editors remove+recreate files)
    if (m_watcher && !m_watcher->files().contains(path))
        m_watcher->addPath(path);
}

// ──────────────────────────────────────────────────────────────
//  Hook dispatch
// ──────────────────────────────────────────────────────────────

int PythonScriptEngine::dispatchPyHooks(PyHook::Type type, const QString &name,
                                       const QStringList &parts, bool rawLineWildcard)
{
    if (!m_pyInited) return EAT_NONE;

    const QVector<int> ids = orderedMatchingHookIds<PyHook>(m_hooks, [&](const PyHook &hook) {
        if (hook.type != type)
            return false;
        if (hook.name == name)
            return true;
        return rawLineWildcard && hook.name == QLatin1String("RAW LINE");
    });

    int eat = EAT_NONE;
    for (int id : ids) {
        const PyHook *hook = findHookById(m_hooks, id);
        if (!hook || !hook->pyCallback)
            continue;
        // Extra refs so an unhook() inside the callback cannot free the
        // callable or userdata while callPyHook is still using them.
        PyObject *cb = static_cast<PyObject *>(hook->pyCallback);
        PyObject *ud = static_cast<PyObject *>(hook->pyUserdata);
        Py_XINCREF(cb);
        Py_XINCREF(ud);

        PyObject *word = nullptr;
        PyObject *wordEol = nullptr;
        buildWordLists(parts, &word, &wordEol);
        const int ret = callPyHook(cb, word, wordEol, ud);
        Py_DECREF(word);
        Py_DECREF(wordEol);
        Py_XDECREF(cb);
        Py_XDECREF(ud);

        eat = foldEat(eat, ret);
        if (eatStopsHooks(eat))
            break;
    }
    return eat;
}

int PythonScriptEngine::handleServerLine(IrcConnection * /*conn*/, const QString &rawLine)
{
    if (!m_pyInited) return EAT_NONE;

    // Tags are stripped and an optional ":prefix" is skipped, so the key is
    // the IRC command ("PRIVMSG", "001", "PING") rather than the tag blob.
    const IrcLineView view = parseIrcLine(rawLine);
    if (view.command.isEmpty() && view.parts.isEmpty())
        return EAT_NONE;
    return dispatchPyHooks(PyHook::Server, view.command, view.parts, true);
}

int PythonScriptEngine::handleCommand(const QString &command, const QStringList &args)
{
    if (!m_pyInited) return EAT_NONE;
    // Command hooks receive the argument list; the command name is not included.
    return dispatchPyHooks(PyHook::Command, command.toUpper(), args, false);
}

int PythonScriptEngine::handlePrintEvent(const QString &event, const QStringList &args)
{
    if (!m_pyInited) return EAT_NONE;
    return dispatchPyHooks(PyHook::Print, event, args, false);
}

// ──────────────────────────────────────────────────────────────
//  HexChat API implementation
// ──────────────────────────────────────────────────────────────

void PythonScriptEngine::command(const QString &cmd)
{
    if (!m_mgr) return;

    // Parse as if the user typed /cmd
    // If it starts with a known command, route through sendMessage
    QString trimmed = cmd.trimmed();
    if (trimmed.isEmpty()) return;

    // If it doesn't start with /, treat as raw command
    if (!trimmed.startsWith('/'))
        trimmed = "/" + trimmed;

    // Route through the manager's sendMessage which handles /commands
    m_mgr->sendMessage("", trimmed);
}

void PythonScriptEngine::prnt(const QString &text)
{
    if (!m_mgr) return;
    // Show text locally in the active channel
    // Access the message model through the manager
    // We emit it as a "system" message to the current view
    m_mgr->sendMessage("", "/ECHO " + text);
}

QString PythonScriptEngine::getInfo(const QString &id)
{
    if (!m_mgr) return {};

    if (id == "channel") {
        // Return active channel
        IrcConnection *conn = m_mgr->activeConnection();
        Q_UNUSED(conn);
        // We need access to activeChannel — use the Q_INVOKABLE or property
        // For now return what we can
        return {};
    }
    if (id == "network" || id == "server" || id == "host") {
        IrcConnection *conn = m_mgr->activeConnection();
        if (conn) return conn->serverHost();
        return {};
    }
    if (id == "nick" || id == "nickname") {
        return m_mgr->currentNick();
    }
    if (id == "topic") {
        return m_mgr->channelTopic();
    }
    if (id == "version") {
        return QCoreApplication::applicationVersion();
    }
    if (id == "away") {
        return {};  // TODO: track away state
    }
    if (id == "event_text") {
        return {};
    }
    return {};
}

int PythonScriptEngine::hookCommand(const QString &name, void *callback, void *userdata, int priority)
{
    PyHook hook;
    hook.type = PyHook::Command;
    hook.name = name;
    hook.pyCallback = callback;
    hook.pyUserdata = userdata;
    hook.priority = priority;
    hook.timer = nullptr;
    hook.id = m_nextHookId++;
    m_hooks.append(hook);
    qDebug() << "[PythonScriptEngine] Hooked command:" << name << "id:" << hook.id;
    return hook.id;
}

int PythonScriptEngine::hookServer(const QString &name, void *callback, void *userdata, int priority)
{
    PyHook hook;
    hook.type = PyHook::Server;
    hook.name = name;
    hook.pyCallback = callback;
    hook.pyUserdata = userdata;
    hook.priority = priority;
    hook.timer = nullptr;
    hook.id = m_nextHookId++;
    m_hooks.append(hook);
    qDebug() << "[PythonScriptEngine] Hooked server event:" << name << "id:" << hook.id;
    return hook.id;
}

int PythonScriptEngine::hookPrint(const QString &name, void *callback, void *userdata, int priority)
{
    PyHook hook;
    hook.type = PyHook::Print;
    hook.name = name;
    hook.pyCallback = callback;
    hook.pyUserdata = userdata;
    hook.priority = priority;
    hook.timer = nullptr;
    hook.id = m_nextHookId++;
    m_hooks.append(hook);
    qDebug() << "[PythonScriptEngine] Hooked print event:" << name << "id:" << hook.id;
    return hook.id;
}

int PythonScriptEngine::hookTimer(int timeout, void *callback, void *userdata)
{
    PyHook hook;
    hook.type = PyHook::Timer;
    hook.name = "TIMER";
    hook.pyCallback = callback;
    hook.pyUserdata = userdata;
    hook.priority = PRI_NORM;
    hook.id = m_nextHookId++;

    QTimer *timer = new QTimer(this);
    timer->setInterval(timeout);
    int hookId = hook.id;
    connect(timer, &QTimer::timeout, this, [this, hookId]() {
        const PyHook *hook = findHookById(m_hooks, hookId);
        if (!hook || !hook->pyCallback)
            return;
        PyObject *cb = static_cast<PyObject *>(hook->pyCallback);
        PyObject *ud = hook->pyUserdata ? static_cast<PyObject *>(hook->pyUserdata) : Py_None;
        Py_INCREF(cb);
        Py_INCREF(ud);

        PyObject *args = PyTuple_Pack(1, ud);
        PyObject *result = PyObject_CallObject(cb, args);
        Py_XDECREF(args);

        bool keepGoing = true;
        if (result) {
            if (PyLong_Check(result) && PyLong_AsLong(result) == 0)
                keepGoing = false;
            else if (result == Py_False)
                keepGoing = false;
            Py_DECREF(result);
        } else {
            PyErr_Print();
            keepGoing = false;
        }
        Py_DECREF(cb);
        Py_DECREF(ud);

        // Re-resolve by id: the callback may have added or removed hooks.
        if (!keepGoing)
            unhook(hookId);
    });
    timer->start();
    hook.timer = timer;

    m_hooks.append(hook);
    qDebug() << "[PythonScriptEngine] Hooked timer:" << timeout << "ms, id:" << hook.id;
    return hook.id;
}

void PythonScriptEngine::unhook(int hookId)
{
    for (int i = 0; i < m_hooks.size(); ++i) {
        if (m_hooks[i].id == hookId) {
            releaseTimer(m_hooks[i].timer);
            Py_XDECREF((PyObject*)m_hooks[i].pyCallback);
            Py_XDECREF((PyObject*)m_hooks[i].pyUserdata);
            m_hooks.removeAt(i);
            qDebug() << "[PythonScriptEngine] Unhooked id:" << hookId;
            return;
        }
    }
}

int PythonScriptEngine::hookUnload(void *callback, void *userdata)
{
    PyHook hook;
    hook.type = PyHook::Unload;
    hook.name = "UNLOAD";
    hook.pyCallback = callback;
    hook.pyUserdata = userdata;
    hook.priority = PRI_NORM;
    hook.timer = nullptr;
    hook.id = m_nextHookId++;
    m_hooks.append(hook);
    qDebug() << "[PythonScriptEngine] Hooked unload, id:" << hook.id;
    return hook.id;
}

// ──────────────────────────────────────────────────────────────
//  QML-accessible script management
// ──────────────────────────────────────────────────────────────

void PythonScriptEngine::loadScript(const QString &path)
{
    if (!m_pyInited) initPython();

    QString fullPath = path;
    // If just a filename, prepend scripts directory
    if (!path.contains('/') && !path.contains('\\'))
        fullPath = m_directory + "/" + path;

    QFileInfo fi(fullPath);
    if (!fi.exists()) {
        emit scriptMessage("File not found: " + fullPath);
        return;
    }

    loadSingleScript(fullPath);
    emit scriptMessage("Loaded: " + fi.fileName());
}

void PythonScriptEngine::unloadScript(const QString &filename)
{
    if (!m_loadedScripts.contains(filename)) {
        emit scriptMessage("Script not loaded: " + filename);
        return;
    }

    // Fire unload hooks belonging to this script, then remove all hooks for it
    for (int i = m_hooks.size() - 1; i >= 0; --i) {
        PyObject *cb = (PyObject*)m_hooks[i].pyCallback;
        if (!cb || !PyFunction_Check(cb)) continue;

        PyObject *code = PyFunction_GetCode(cb);
        if (!code) continue;

        PyObject *pyFilename = PyObject_GetAttrString(code, "co_filename");
        if (!pyFilename || !PyUnicode_Check(pyFilename)) {
            Py_XDECREF(pyFilename);
            continue;
        }

        const char *fn = PyUnicode_AsUTF8(pyFilename);
        bool match = fn && QString::fromUtf8(fn) == filename;
        Py_XDECREF(pyFilename);

        if (!match) continue;

        // Fire unload callbacks before removing
        if (m_hooks[i].type == PyHook::Unload) {
            PyObject *ud = m_hooks[i].pyUserdata ? (PyObject*)m_hooks[i].pyUserdata : Py_None;
            PyObject *args = PyTuple_Pack(1, ud);
            PyObject *result = PyObject_CallObject(cb, args);
            Py_XDECREF(args);
            if (result) {
                Py_DECREF(result);
            } else {
                PyErr_Print();
            }
        }

        releaseTimer(m_hooks[i].timer);
        Py_XDECREF((PyObject*)m_hooks[i].pyCallback);
        Py_XDECREF((PyObject*)m_hooks[i].pyUserdata);
        m_hooks.removeAt(i);
    }

    m_loadedScripts.removeAll(filename);
    m_scriptInfo.remove(filename);
    emit loadedScriptsChanged();
    emit scriptMessage("Unloaded: " + filename);
    qDebug() << "[PythonScriptEngine] Unloaded:" << filename;
}

QString PythonScriptEngine::scriptPath(const QString &filename) const
{
    return m_scriptPaths.value(filename, m_directory + "/" + filename);
}

void PythonScriptEngine::reloadScript(const QString &filename)
{
    QString fullPath = scriptPath(filename);
    if (!QFileInfo::exists(fullPath)) {
        emit scriptMessage("File not found: " + fullPath);
        return;
    }

    // Unload hooks then reload
    unloadScript(filename);
    loadSingleScript(fullPath);
    emit scriptMessage("Reloaded: " + filename);
}

void PythonScriptEngine::reloadAll()
{
    QStringList scripts = m_loadedScripts;
    for (const QString &s : scripts) {
        reloadScript(s);
    }
    emit scriptMessage("Reloaded all scripts");
}

void PythonScriptEngine::openScriptsFolder()
{
    QDesktopServices::openUrl(QUrl::fromLocalFile(m_directory));
}

QString PythonScriptEngine::scriptInfo(const QString &filename) const
{
    return m_scriptInfo.value(filename, filename);
}
