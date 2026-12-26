//Copyright(C) 2026 Lost Empire Entertainment
//This program comes with ABSOLUTELY NO WARRANTY.
//This is free software, and you are welcome to redistribute it under certain conditions.
//Read LICENSE.md for more information.

#include "graphics/kw_window_global.hpp"

#if defined(KLIN_ANY)

#include <X11/Xlib.h>
#include <X11/extensions/XI2.h>
#include <X11/extensions/XInput2.h>
#include <X11/Xatom.h>
#include <sys/wait.h>
#include <glib.h>
#include <cpuid.h>
#include <libnotify/notify.h>
#include <canberra.h>
#include <unistd.h>
#include <sys/stat.h>

#include <string>
#include <array>
#include <sstream>
#include <cstdlib>

#include "core_utils.hpp"
#include "log_utils.hpp"
#include "string_utils.hpp"

#include "core/kw_core.hpp"
#include "core/kw_input.hpp"
#include "core/kw_crash.hpp"

using KalaHeaders::KalaCore::FromVar;
using KalaHeaders::KalaCore::RemoveDuplicates;

using KalaHeaders::KalaLog::Log;
using KalaHeaders::KalaLog::LogType;

using KalaHeaders::KalaString::SplitString;
using KalaHeaders::KalaString::IsStringInRange;

using KalaWindow::Graphics::Window_Global;
using KalaWindow::Core::KalaWindowCore;
using KalaWindow::Core::Input;
using KalaWindow::Core::MIN_NAME_LENGTH;
using KalaWindow::Core::MAX_NAME_LENGTH;
using KalaWindow::Core::CrashHandler;

using std::string;
using std::to_string;
using std::array;
using std::error_code;
using std::istringstream;

static bool foundCanberra = true;
static bool foundNotify = true;

static string appName = "KalaWindow app";

static ca_context* canberra{};

static bool CommandExists(const string& cmd)
{
    if (cmd.empty()) return false;
    
    const char* env = getenv("PATH");
    if (!env) return false;
    
    istringstream paths(env);
    string dir{};
    
    while (getline(paths, dir, ':'))
    {
        string path = (dir.empty() ? "." : dir) + "/" + cmd;
        
        struct stat info{};
        
        if (stat(path.c_str(), &info) == 0
            && S_ISREG(info.st_mode)
            && access(path.c_str(), X_OK) == 0)
        {
            return true;
        }
    }
    
    return false;
}

static int ErrorHandler(
    Display* display,
    XErrorEvent* error)
{
    if (!display)
    {
        KalaWindowCore::ForceClose(
            "KalaWindow global window error",
            "Failed to call X11 error handler because the attached display was invalid!");
    }

    char buffer[512]{};
    XGetErrorText(
        display,
        error->error_code,
        buffer,
        sizeof(buffer));

    string source = "X11_CORE";
    int decodedCode = error->error_code;

    if (error->request_code == Window_Global::GetGlobalData().xiOpcode)
    {
        source = "XI2";
        decodedCode = error->error_code - Window_Global::GetGlobalData().xiErrorBase;
    }

    Log::Print(
        source + " Error: " + to_string(decodedCode) + "\n"
            + "request: " + to_string(error->request_code) + "\n"
            + "minor: " + to_string(error->minor_code) + "\n"
            + "reason: " + buffer,
        "KW_WINDOW_GLOBAL",
        LogType::LOG_ERROR,
        2);

    return 0; //tells X to continue
}

static int IOErrorHandler(Display*) //discard unused variable
{
    KalaWindowCore::ForceClose(
        "KalaWindow global window error",
        "Fatal X11 IO error was detected and the program must close!");

    return 0; //tells X to exit
}

namespace KalaWindow::Graphics
{
	static bool isInitialized{};
	static bool isVerboseLoggingEnabled{};

    static X11GlobalData globalData{};

	bool Window_Global::IsVerboseLoggingEnabled() { return isVerboseLoggingEnabled; }
    void Window_Global::SetVerboseLoggingState(bool newState) { isVerboseLoggingEnabled = newState; }

    const string& Window_Global::GetAppName() { return appName; }
    void Window_Global::SetAppName(string_view newAppName)
    {
        bool outResult{};
        string err = IsStringInRange(
            newAppName, 
            MIN_NAME_LENGTH, 
            MAX_NAME_LENGTH, 
            outResult);

        if (!err.empty())
        {
            Log::Print(
                "Failed to set app name! Reason: " + err,
                "KW_WINDOW_GLOBAL",
                LogType::LOG_WARNING);

            return;
        }
        if (!outResult)
        {
            Log::Print(
                "Failed to set app name because it was out of range!",
                "KW_WINDOW_GLOBAL",
                LogType::LOG_WARNING);

            return;
        }

        appName = newAppName;

        Log::Print(
            "Set app name to '" + appName + "'.",
            "KW_WINDOW_GLOBAL",
            LogType::LOG_SUCCESS);
    }

    void Window_Global::Initialize()
    {
		CrashHandler::Initialize();

        if (!CommandExists("zenity"))
        {
            KalaWindowCore::ForceClose(
                "KalaWindow global window error",
                "Failed to initialize global window because zenity is missing!");
        }
        if (!CommandExists("notify-send"))
        {
            foundNotify = false;

            Log::Print(
                "Libnotify was not found! Notifications will not work.",
                "KW_WINDOW_GLOBAL",
                LogType::LOG_WARNING);
        }
        if (!CommandExists("canberra-gtk-play"))
        {
            foundCanberra = false;

            Log::Print(
                "Libcanberra was not found! System sounds will not work.",
                "KW_WINDOW_GLOBAL",
                LogType::LOG_WARNING);
        }

        Display* display = XOpenDisplay(nullptr);
        if (!display)
        {
            KalaWindowCore::ForceClose(
                "KalaWindow global window error",
                "Failed to initialize global window because the created display was invalid!");
        }

        XSetErrorHandler(ErrorHandler);
        XSetIOErrorHandler(IOErrorHandler);

        XIM xim = XOpenIM(display, nullptr, nullptr, nullptr);

        Window root = DefaultRootWindow(display);

        int event{};
        int error{};
        int opCode{};

        Bool xQueryExtensionStatus = XQueryExtension(
            display,
            "XInputExtension",
            &opCode,
            &event,
            &error);

        if (!xQueryExtensionStatus)
        {
            KalaWindowCore::ForceClose(
                "KalaWindow global window error",
                "XInput event is not available!");
        }

        int major = 2;
        int minor{};

        Status status = XIQueryVersion(
            display, 
            &major, 
            &minor);

        if (status != Success)
        {
            KalaWindowCore::ForceClose(
                "KalaWindow global window error",
                "XInput2 is not available! Reason: " + to_string(status));
        }

        XIEventMask mask{};
        unsigned char maskData[(XI_LASTEVENT + 7) / 8]{};

        mask.deviceid = XIAllMasterDevices;
        mask.mask_len = sizeof(maskData);
        mask.mask = maskData;

        XISetMask(mask.mask, XI_RawMotion);

        XISelectEvents(
            display, 
            root, 
            &mask, 
            1);

        //flush now and detect errors via ErrorHandler
        XSync(display, False);

        Atom utf8 = XInternAtom(
            display, 
            "UTF8_STRING", 
            False);

        Atom xdndAware = XInternAtom(
            display,
            "XdndAware",
            False);
        Atom xdndEnter = XInternAtom(
            display,
            "XdndEnter",
            False);
        Atom xdndPosition = XInternAtom(
            display,
            "XdndPosition",
            False);
        Atom xdndDrop = XInternAtom(
            display,
            "XdndDrop",
            False);
        Atom xdndStatus = XInternAtom(
            display,
            "XdndStatus",
            False);
        Atom xdndFinished = XInternAtom(
            display,
            "XdndFinished",
            False);
        Atom xdndActionCopy = XInternAtom(
            display,
            "XdndActionCopy",
            False);
        Atom xdndSelection = XInternAtom(
            display,
            "XdndSelection",
            False);
        Atom xdndTypeList = XInternAtom(
            display,
            "XdndTypeList",
            False);
        Atom textUri = XInternAtom(
            display,
            "text/uri-list",
            False);

        Atom net_wm_name = XInternAtom(
            display, 
            "_NET_WM_NAME", 
            False);

        Atom net_wm_pid = XInternAtom(
            display,
            "_NET_WM_PID",
            False);

        Atom net_frame_extents = XInternAtom(
            display,
            "_NET_FRAME_EXTENTS",
            False);

        Atom net_active_window = XInternAtom(
            display,
            "_NET_ACTIVE_WINDOW",
            False);

        Atom net_wm_window_type = XInternAtom(
            display,
            "_NET_WM_WINDOW_TYPE",
            False);
        Atom net_wm_window_type_normal = XInternAtom(
            display,
            "_NET_WM_WINDOW_TYPE_NORMAL",
            False);

        Atom net_wm_allowed_actions = XInternAtom(
            display,
            "_NET_WM_ALLOWED_ACTIONS",
            False);
        Atom net_wm_action_resize = XInternAtom(
            display,
            "_NET_WM_ACTION_RESIZE",
            False);

        Atom net_wm_state = XInternAtom(
            display,
            "_NET_WM_STATE",
            False);
        Atom net_wm_state_hidden = XInternAtom(
            display,
            "_NET_WM_STATE_HIDDEN",
            False);
        Atom net_wm_state_fullscreen = XInternAtom(
            display,
           "_NET_WM_STATE_FULLSCREEN",
            False);
        Atom net_wm_state_maximized_horizontal = XInternAtom(
            display,
           "_NET_WM_STATE_MAXIMIZED_HORZ",
            False);
        Atom net_wm_state_maximized_vertical = XInternAtom(
            display,
           "_NET_WM_STATE_MAXIMIZED_VERT",
            False);
        Atom net_wm_state_above = XInternAtom(
            display,
           "_NET_WM_STATE_ABOVE",
            False);
        Atom net_wm_state_skip_taskbar = XInternAtom(
            display,
           "_NET_WM_STATE_SKIP_TASKBAR",
            False);

        Atom wm_delete = XInternAtom(
            display,
            "WM_DELETE_WINDOW",
            False);

        globalData.display = FromVar(display);
        globalData.window_root = FromVar(root);

        globalData.xim = FromVar(xim);

        globalData.xiErrorBase = error;
        globalData.xiOpcode = opCode;

        globalData.atom_utf8 = FromVar(utf8);

        globalData.atom_xDndAware      = FromVar(xdndAware);
        globalData.atom_xDndEnter      = FromVar(xdndEnter);
        globalData.atom_xDndPosition   = FromVar(xdndPosition);
        globalData.atom_xDndDrop       = FromVar(xdndDrop);
        globalData.atom_xDndStatus     = FromVar(xdndStatus);
        globalData.atom_xDndFinished   = FromVar(xdndFinished);
        globalData.atom_xDndActionCopy = FromVar(xdndActionCopy);
        globalData.atom_xDndSelection  = FromVar(xdndSelection);
        globalData.atom_xDndTypeList   = FromVar(xdndTypeList);
        globalData.atom_textUri        = FromVar(textUri);
        
        globalData.atom_net_active_window = FromVar(net_active_window);

        globalData.atom_net_frame_extents = FromVar(net_frame_extents);

        globalData.atom_net_wm_name = FromVar(net_wm_name);
        globalData.atom_net_wm_pid  = FromVar(net_wm_pid);

        globalData.atom_net_wm_window_type        = FromVar(net_wm_window_type);
        globalData.atom_net_wm_window_type_normal = FromVar(net_wm_window_type_normal);

        globalData.atom_net_wm_allowed_actions = FromVar(net_wm_allowed_actions);
        globalData.atom_net_wm_action_resize   = FromVar(net_wm_action_resize);

        globalData.atom_net_wm_state                      = FromVar(net_wm_state);
        globalData.atom_net_wm_state_hidden               = FromVar(net_wm_state_hidden);
        globalData.atom_net_wm_state_fullscreen           = FromVar(net_wm_state_fullscreen);
        globalData.atom_net_wm_state_maximized_horizontal = FromVar(net_wm_state_maximized_horizontal);
        globalData.atom_net_wm_state_maximized_vertical   = FromVar(net_wm_state_maximized_vertical);
        globalData.atom_net_wm_state_above                = FromVar(net_wm_state_above);
        globalData.atom_net_wm_state_skip_taskbar         = FromVar(net_wm_state_skip_taskbar);

        globalData.atom_wm_delete = FromVar(wm_delete);

        //initialize libnotify
        if (foundNotify
            && !notify_init("KalaWindow"))
        {
            KalaWindowCore::ForceClose(
                "KalaWindow global window error",
                "Failed to initialize notify!");
        }

        //initialize canberra
        if (foundCanberra
            && (ca_context_create(&canberra) != CA_SUCCESS
            || !canberra))
        {
            KalaWindowCore::ForceClose(
                "KalaWindow global window error",
                "Failed to initialize Canberra!");
        }

        isInitialized = true;

		Log::Print(
			"Initialized global window context!",
			"KW_WINDOW_GLOBAL",
			LogType::LOG_SUCCESS);
    }

    bool Window_Global::IsInitialized() { return isInitialized; }

    const X11GlobalData& Window_Global::GetGlobalData() { return globalData; }

    PopupResult Window_Global::CreatePopup(
		string_view title,
		string_view message,
		PopupAction action,
		PopupType type) 
    { 
        auto get_result = [action](const vector<char*>& execArgs) -> PopupResult
            {
                int pipefd[2]{};
                if (pipe(pipefd) == -1) return PopupResult::NONE;

                pid_t pid = fork();

                if (pid == -1)
                {
                    close(pipefd[0]);
                    close(pipefd[1]);
                    return PopupResult::NONE;
                }

                if (pid == 0)
                {
                    close(pipefd[0]);

                    dup2(pipefd[1], STDOUT_FILENO);
                    close(pipefd[1]);

                    execvp("zenity", execArgs.data());
                    _exit(127);
                }

                close(pipefd[1]);

                string output{};
                char buffer[256]{};

                ssize_t bytes{};
                while ((bytes = read(pipefd[0], buffer, sizeof(buffer))) > 0)
                {
                    output.append(buffer, bytes);
                }

                close(pipefd[0]);

                int status{};
                if (waitpid(pid, &status, 0) == -1
                    || !WIFEXITED(status))
                {
                    return PopupResult::NONE;
                }

                int code = WEXITSTATUS(status);

                if (code == 127) return PopupResult::NONE;

                if (code == 0)
                {
                    switch (action)
                    {
                    default:
                    case PopupAction::OK:
                    case PopupAction::OK_CANCEL:
                        return PopupResult::OK;
                    case PopupAction::RETRY_CANCEL:
                        return PopupResult::RETRY;
                    case PopupAction::YES_NO:
                    case PopupAction::YES_NO_CANCEL:
                        return PopupResult::YES;
                    }
                }
                else
                {
                    switch (action)
                    {
                    default: return PopupResult::CANCEL;
                    case PopupAction::YES_NO:
                        return PopupResult::NO;
                    case PopupAction::YES_NO_CANCEL:
                        return output == "No\n" || output == "No"
                            ? PopupResult::NO
                            : PopupResult::CANCEL;
                    }
                }
            };

        vector<string> args{};
        args.emplace_back("zenity");

        string typeStr{};
        string actionStr{};

        switch (type)
        {
            default:
            case PopupType::TYPE_INFO:
            {
                typeStr = "info";
                args.emplace_back("--icon=dialog-information");
                break;
            }
            case PopupType::TYPE_WARNING:
            {
                typeStr = "warning";
                args.emplace_back("--icon=dialog-warning");
                break;
            }
            case PopupType::TYPE_ERROR:
            {
                typeStr = "error";
                args.emplace_back("--icon=dialog-error");
                break;
            }
            case PopupType::TYPE_QUESTION:
            {
                typeStr = "question";
                args.emplace_back("--icon=dialog-question");
                break;
            }
        }

        switch (action)
        {
        default:
        case PopupAction::OK:
            actionStr = "ok";
            args.emplace_back("--info");
            break;

        case PopupAction::OK_CANCEL:
            actionStr = "ok_cancel";
            args.emplace_back("--question");
            args.emplace_back("--ok-label=OK");
            args.emplace_back("--cancel-label=Cancel");
            break;
        case PopupAction::RETRY_CANCEL:
            actionStr = "retry_cancel";
            args.emplace_back("--question");
            args.emplace_back("--ok-label=Retry");
            args.emplace_back("--cancel-label=Cancel");
            break;

        case PopupAction::YES_NO:
            actionStr = "yes_no";
            args.emplace_back("--question");
            args.emplace_back("--ok-label=Yes");
            args.emplace_back("--cancel-label=No");
            break;
        case PopupAction::YES_NO_CANCEL:
            actionStr = "yes_no_cancel";
            args.emplace_back("--question");
            args.emplace_back("--ok-label=Yes");
            args.emplace_back("--cancel-label=Cancel");
            args.emplace_back("--extra-button=No");
            break;
        }

		string finalTitle = title.empty() ? "NO TITLE" : string(title);

		string finalMessage = message.empty() ? "NO MESSAGE" : string(message);
        //do not parse message as markdown
        gchar* escapedMessage = g_markup_escape_text(finalMessage.c_str(), -1);
        finalMessage = escapedMessage;
        g_free(escapedMessage);

        args.emplace_back("--title=" + finalTitle);
        args.emplace_back("--text=" + finalMessage);

        vector<char*> execArgs{};
        for (auto& s : args) execArgs.push_back(s.data());
        execArgs.push_back(nullptr);

        if (isVerboseLoggingEnabled)
        {
            Log::Print(
                "Created popup '" + string(title) + "' with type '" + typeStr + "' and action '" + actionStr + "'.",
                "KW_WINDOW_GLOBAL",
                LogType::LOG_VERBOSE);
        }

        return get_result(execArgs);
    }

    vector<path> Window_Global::GetFiles(
        FileType type,
        vector<string>&& customTypes,
        path&& requiredRoot,
        bool multiple)
    {
        auto clear_all_inputs = []() -> void
            {
                for (Input* i : Input::GetRegistry().GetAllContent())
                {
                    if (!i)
                    {
                        KalaWindowCore::ForceClose(
                            "KalaWindow global window error",
                            "Failed to get files because an input was invalid!");
                    }
                    i->ClearInputEvents(true);
                }
            };

        if (multiple
            && type == FileType::FOLDER)
        {
            Log::Print(
                "Multiple flag was used together with FILE_FOLDER! This will not work and will only select one folder.",
                "KW_WINDOW_GLOBAL",
                LogType::LOG_WARNING);
        }

        string cmd = "zenity --file-selection";
        if (multiple) cmd += " --multiple";
        if (!requiredRoot.empty()) cmd += " --filename='" + requiredRoot.string() + "/'";

        switch (type)
		{
		default:
		case FileType::ANY:
        case FileType::EXE:
            cmd += " --separator='|' --file-filter='All Files | *'";
            break;
        case FileType::FOLDER:
            cmd += " --directory";
            break;
        case FileType::CUSTOM:
            RemoveDuplicates(customTypes);

            if (customTypes.empty())
            {
                Log::Print(
                    "Failed to get files because FILE_CUSTOM was selected but no types were passed!",
                    "KW_WINDOW_GLOBAL",
                    LogType::LOG_WARNING);

                clear_all_inputs();
                return {};
            }

            string targetTypes{};
            for (const auto& t : customTypes)
            {
                if (t.starts_with("."))        targetTypes += "*" + t + " ";  //add missing * in front of .extension
                else if (!t.starts_with("*.")) targetTypes += "*." + t + " "; //add missing *. in front of extension
                else                              targetTypes += t + " ";        //do nothing if its already *.extension
            }
            targetTypes.pop_back();

            cmd += " --separator='|' --file-filter='Target Files | " + targetTypes + "'";
            break;
        }

        array<char, 4096> buf{};
        string raw{};

        FILE* pipe = popen(cmd.c_str(), "r");
        if (!pipe)
        {
            Log::Print(
                "Failed to get files because pipe for command '" + cmd + "' couldn't be opened!",
                "KW_WINDOW_GLOBAL",
                LogType::LOG_ERROR,
                2);

            clear_all_inputs();
            return {};
        }

        while (fgets(buf.data(), scast<int>(buf.size()), pipe))
        {
            raw += buf.data();
        }
        int status = pclose(pipe);

        if (raw.empty())
        {
            if (status == 1)
            {
                Log::Print(
                    "File selection was cancelled by user.",
                    "KW_WINDOW_GLOBAL",
                    LogType::LOG_INFO);
            }
            else
            {
                Log::Print(
                    "Failed to get files! Zenity command '" + cmd + "', error code '" + to_string(status) + "'",
                    "KW_WINDOW_GLOBAL",
                    LogType::LOG_ERROR,
                    2);
            }

            clear_all_inputs();
            return {};
        }
        if (raw.back() == '\n') raw.pop_back();

        clear_all_inputs();

        vector<string> stringResult{}; 
        string err = SplitString(
            raw, 
            "|", 
            stringResult);
        
        if (!err.empty())
        {
            KalaWindowCore::ForceClose(
                "KalaWindow global window error",
                "Failed to get paths for discard check during GetFiles! Reason: " + err);
        }

        vector<path> result{};
        result.reserve(stringResult.size());
        for (auto& s : stringResult)
        {
            if (!requiredRoot.empty())
            {
                error_code ec;
                auto rel = relative(s, requiredRoot, ec);
                if (ec 
                    || rel.empty()
                    || rel.native().starts_with(".."))
                {
                    Log::Print(
                        "Discarded file or directory '" + s 
                        + "' because it was not within the required root!",
                        "KW_WINDOW_GLOBAL",
                        LogType::LOG_WARNING);

                    continue;
                }
            }

            result.emplace_back(std::move(s));
        }

        if (isVerboseLoggingEnabled)
        {
            string resultStr{};

            for (const path& f : result)
            {
                resultStr += f.string() + ", ";
            }
            resultStr.pop_back();
            resultStr.pop_back();

            Log::Print(
                "Retrieved files from getfiles: " + resultStr,
                "KW_WINDOW_GLOBAL",
                LogType::LOG_VERBOSE);
        }

        return result;
    }

    void Window_Global::CreateNotification(
		string_view title,
		string_view message)
    {
        if (!foundNotify)
        {
            Log::Print(
                "Failed to create notification because libnotify was not found!",
                "KW_WINDOW_GLOBAL",
                LogType::LOG_ERROR,
                2);

            return;
        }

        NotifyNotification* notif = notify_notification_new(
            title.data(),
            message.data(),
            "dialog-information");

        if (!notif)
        {
            Log::Print(
                "Failed to allocate notification!",
                "KW_WINDOW_GLOBAL",
                LogType::LOG_ERROR,
                2);

            return;
        }

        GError *error = NULL;
        if (!notify_notification_show(
            notif,
            &error))
        {
            string errorMessage = "Failed to show notification! Reason: ";
            errorMessage += error 
                ? error->message
                : "Unknown error";

            Log::Print(
                errorMessage,
                "KW_WINDOW_GLOBAL",
                LogType::LOG_ERROR,
                2);

            g_error_free(error);
        }

        g_object_unref(G_OBJECT(notif));

		if (isVerboseLoggingEnabled)
		{
			Log::Print(
				"Created notification '" + string(title) + "'!",
				"KW_WINDOW_GLOBAL",
				LogType::LOG_VERBOSE);
		}
    }

    void Window_Global::PlaySystemSound(SoundType type)
    {
        if (!foundCanberra)
        {
            Log::Print(
                "Failed to create system sound because libcanberra was not found!",
                "KW_WINDOW_GLOBAL",
                LogType::LOG_ERROR,
                2);

            return;
        }

        string soundType{};
        switch (type)
        {
        case SoundType::TYPE_OK:
            soundType = "dialog-information";
            break;
        case SoundType::TYPE_ERROR:
            soundType = "dialog-error";
            break;
        }

        ca_context_play(
            canberra,
            0,
            CA_PROP_EVENT_ID,
            soundType.c_str(),
            CA_PROP_CANBERRA_CACHE_CONTROL,
            "permanent",
            NULL);

		if (isVerboseLoggingEnabled)
		{
			Log::Print(
				"Played sound type '" + soundType + "'!",
				"KW_WINDOW_GLOBAL",
				LogType::LOG_VERBOSE);
		}
    }

    void Window_Global::Shutdown()
    {
        if (foundNotify) notify_uninit();
        if (foundCanberra
            && canberra)
        {
            ca_context_destroy(canberra);
            canberra = nullptr;
        }
    }
}

#endif //KLIN_ANY