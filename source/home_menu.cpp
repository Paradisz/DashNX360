#include "home_menu.hpp"
#include "homebrew_loader.hpp"
#include "title_override.hpp"
#include <cstdio>

#ifdef DASHX_HOME
extern "C" {
u32 __nx_applet_type = AppletType_SystemApplet;
size_t __nx_heap_size = 0x4000000;
}
#endif

namespace {
constexpr u32 HomeShortPress = 20;
constexpr u32 PowerShortPress = 22;
constexpr u32 ApplicationExited = 6;
constexpr u32 HomeRequest = 2;
constexpr u32 GeneralChannelMagic = 0x534d4153;

struct SelectedUserArgument {
    u32 magic = 0xc79497ca;
    u8 selected = 1;
    u8 padding[3]{};
    AccountUid uid{};
    u8 reserved[0x70]{};
};
static_assert(sizeof(SelectedUserArgument) == 0x88);

void logLaunchFailure(u64 title, const char* stage, Result result) {
    if (R_SUCCEEDED(result)) return;
    if (auto* file = std::fopen("sdmc:/switch/dashx360switch/launch.log", "a")) {
        std::fprintf(file, "%s title=%016llX rc=0x%08X\n", stage,
                     static_cast<unsigned long long>(title), static_cast<unsigned>(result));
        std::fclose(file);
    }
}

}

HomeMenu::HomeMenu() {
    if (enabled()) {
        const Result result = clearTitleOverride(&armedOverrideTitle);
        logLaunchFailure(armedOverrideTitle, "recover-override", result);
    }
}

HomeMenu::~HomeMenu() {
    clearLaunchOverride();
    if (childOpen) appletHolderClose(&child);
    appletApplicationClose(&game);
}

Result HomeMenu::clearLaunchOverride() {
    if (!armedOverrideTitle) return 0;
    const Result result = clearTitleOverride();
    logLaunchFailure(armedOverrideTitle, "clear-title-override", result);
    if (launchCode) launchCode->logStage("clear-title-override", result);
    if (R_SUCCEEDED(result)) armedOverrideTitle = 0;
    return result;
}

bool HomeMenu::enabled() {
#ifdef DASHX_HOME
    return appletGetAppletType() == AppletType_SystemApplet;
#else
    return false;
#endif
}

bool HomeMenu::active() {
    return serviceIsActive(&game.s) && !appletApplicationCheckFinished(&game);
}

Result HomeMenu::resume() {
    if (!active() || closePending) return MAKERESULT(Module_Libnx, LibnxError_NotInitialized);
    Result result = appletUnlockForeground();
    if (R_SUCCEEDED(result)) result = appletApplicationRequestForApplicationToGetForeground(&game);
    if (R_SUCCEEDED(result)) foreground = true;
    return result;
}

Result HomeMenu::startAppletHomebrew(const HomebrewTarget& target) {
    if (childOpen || active()) return MAKERESULT(Module_Libnx, LibnxError_AlreadyInitialized);
    constexpr u64 albumProgramId = 0x010000000000100d;
    auto code = std::make_unique<HomebrewCode>();
    Result result = code->start(albumProgramId, true);
    if (R_FAILED(result)) return result;
    result = appletCreateLibraryApplet(&child, AppletId_LibraryAppletPhotoViewer, LibAppletMode_AllForeground);
    code->logStage("create-applet", result);
    if (R_FAILED(result)) return result;
    LibAppletArgs args{};
    libappletArgsCreate(&args, 0);
    libappletArgsSetPlayStartupSound(&args, true);
    result = libappletArgsPush(&args, &child);
    if (R_SUCCEEDED(result)) result = libappletPushInData(&child, &target, sizeof(target));
    code->logStage("push-applet-request", result);
    if (R_SUCCEEDED(result)) {
        result = appletHolderStart(&child);
        code->logStage("start-applet", result);
    }
    if (R_FAILED(result)) appletHolderClose(&child);
    else {
        childOpen = true;
        launchCode = std::move(code);
    }
    return result;
}

Result HomeMenu::start(u64 title, const AccountUid& user, const HomebrewTarget* target) {
    if (active()) {
        return title == titleId && !target ? resume() : MAKERESULT(Module_Libnx, LibnxError_AlreadyInitialized);
    }
    appletApplicationClose(&game);
    titleId = 0;
    closePending = false;
    launchCode.reset();
    std::unique_ptr<HomebrewCode> code;
    if (armedOverrideTitle && (target || title == armedOverrideTitle)) {
        const Result cleared = clearLaunchOverride();
        if (R_FAILED(cleared)) return cleared;
    }
    if (target) {
        code = std::make_unique<HomebrewCode>();
        const Result registered = code->start(title, false);
        if (R_FAILED(registered)) return registered;
        overrideCleanupAttempted = false;
        armedOverrideTitle = title;
        const Result armed = armTitleOverride(title);
        code->logStage("arm-title-override", armed);
        if (R_FAILED(armed)) {
            clearLaunchOverride();
            return armed;
        }
    }
    Result result = appletCreateApplication(&game, title);
    if (code) code->logStage("create-application", result);
    else logLaunchFailure(title, "create-application", result);
    if (R_FAILED(result)) {
        if (code) clearLaunchOverride();
        return result;
    }

    const SelectedUserArgument argument{.uid = user};
    AppletStorage storage{};
    result = appletCreateStorage(&storage, sizeof(argument));
    if (R_SUCCEEDED(result)) {
        result = appletStorageWrite(&storage, 0, &argument, sizeof(argument));
        if (R_SUCCEEDED(result)) {
            result = appletApplicationPushLaunchParameter(&game, AppletLaunchParameterKind_PreselectedUser, &storage);
        } else {
            appletStorageClose(&storage);
        }
    }
    if (R_SUCCEEDED(result) && target) {
        result = appletCreateStorage(&storage, sizeof(*target));
        if (R_SUCCEEDED(result)) {
            result = appletStorageWrite(&storage, 0, target, sizeof(*target));
            if (R_SUCCEEDED(result)) {
                result = appletApplicationPushLaunchParameter(&game, AppletLaunchParameterKind_UserChannel, &storage);
            } else {
                appletStorageClose(&storage);
            }
        }
    }
    if (code) code->logStage("push-application-request", result);
    if (R_SUCCEEDED(result)) result = appletUnlockForeground();
    if (R_SUCCEEDED(result)) result = appletApplicationStart(&game);
    if (code) code->logStage("start-application", result);
    else logLaunchFailure(title, "start-application", result);
    if (R_FAILED(result)) {
        if (code) clearLaunchOverride();
        appletApplicationClose(&game);
        return result;
    }
    titleId = title;
    launchCode = std::move(code);
    result = appletApplicationRequestForApplicationToGetForeground(&game);
    if (R_SUCCEEDED(result)) foreground = true;
    if (launchCode) launchCode->logStage("foreground-application", result);
    else logLaunchFailure(title, "foreground-application", result);
    return result;
}

Result HomeMenu::closeGame() {
    if (!active()) return MAKERESULT(Module_Libnx, LibnxError_NotInitialized);
    if (closePending) return 0;
    const Result result = appletApplicationRequestExit(&game);
    if (R_SUCCEEDED(result)) closePending = true;
    return result;
}

void HomeMenu::showHome() {
    if (R_SUCCEEDED(appletRequestToGetForeground())) foreground = false;
}

bool HomeMenu::update(bool& redraw) {
    if (!enabled()) return appletMainLoop();
    if (launchCode) launchCode->flushTrace();
    if (armedOverrideTitle && !overrideCleanupAttempted && launchCode && launchCode->codeSessionClosed()) {
        overrideCleanupAttempted = true;
        clearLaunchOverride();
    }

    u32 message = 0;
    if (R_SUCCEEDED(appletGetMessage(&message))) {
        switch (message) {
        case AppletMessage_RequestToDisplay:
            appletApproveToDisplay();
            showHome();
            redraw = true;
            break;
        case HomeShortPress:
            if (childOpen) {
                appletHolderRequestExit(&child);
            } else if (foreground) {
                showHome();
            } else if (active() && !closePending) {
                resume();
            } else {
                showHome();
            }
            redraw = true;
            break;
        case PowerShortPress:
            appletStartSleepSequence(true);
            break;
        case ApplicationExited:
            redraw = true;
            break;
        default:
            if (!appletProcessMessage(message)) return false;
        }
    }
    if (childOpen && appletHolderCheckFinished(&child)) {
        appletHolderJoin(&child);
        if (launchCode) launchCode->logStage("applet-exit-reason", appletHolderGetExitReason(&child));
        appletHolderClose(&child);
        childOpen = false;
        launchCode.reset();
        showHome();
        redraw = true;
    }
    AppletStorage storage{};
    if (R_SUCCEEDED(appletPopFromGeneralChannel(&storage))) {
        u32 header[4]{};
        if (R_SUCCEEDED(appletStorageRead(&storage, 0, header, sizeof(header))) &&
            header[0] == GeneralChannelMagic && header[2] == HomeRequest) {
            showHome();
            redraw = true;
        }
        appletStorageClose(&storage);
    }
    if (serviceIsActive(&game.s) && !active()) {
        clearLaunchOverride();
        appletApplicationClose(&game);
        titleId = 0;
        closePending = false;
        launchCode.reset();
        showHome();
        redraw = true;
    }
    return true;
}
