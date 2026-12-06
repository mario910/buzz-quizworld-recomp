#pragma once

#include <QProcess>
#ifdef Q_OS_WIN
#include <qt_windows.h>
#endif

inline void configureWindowsChild(QProcess& process, bool showGameWindow = false) {
#ifdef Q_OS_WIN
    process.setCreateProcessArgumentsModifier([showGameWindow](QProcess::CreateProcessArguments* args) {
        args->flags = (args->flags & ~static_cast<DWORD>(CREATE_NEW_CONSOLE)) | CREATE_NO_WINDOW;
        if (showGameWindow) {
            // A game's first ShowWindow can inherit the launcher's minimized or hidden state.
            args->startupInfo->dwFlags |= STARTF_USESHOWWINDOW;
            args->startupInfo->wShowWindow = SW_SHOWNORMAL;
        }
    });
#else
    Q_UNUSED(process)
    Q_UNUSED(showGameWindow)
#endif
}
