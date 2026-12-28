#pragma once
#include <QByteArray>
#include <QFileInfo>
#include <QProcess>
#ifdef Q_OS_WIN
#include <qt_windows.h>
#include <wincred.h>
#elif defined(Q_OS_MACOS)
#include <Security/Security.h>
#endif

namespace rpcnAccount {
// One account per OS user. Never fall back to settings or a file.
enum Operation { Load, Save, Forget };
inline bool access(Operation op, QByteArray &value) {
#ifdef Q_OS_WIN
    wchar_t target[] = L"BuzzSetup/RPCN";
    if (op == Forget)
        return CredDeleteW(target, CRED_TYPE_GENERIC, 0) || GetLastError() == ERROR_NOT_FOUND;
    if (op == Load) {
        PCREDENTIALW item = nullptr;
        if (!CredReadW(target, CRED_TYPE_GENERIC, 0, &item))
            return false;
        value = QByteArray(reinterpret_cast<char *>(item->CredentialBlob), item->CredentialBlobSize);
        CredFree(item);
        return true;
    }
    CREDENTIALW item{};
    item.Type = CRED_TYPE_GENERIC;
    item.TargetName = target;
    item.Persist = CRED_PERSIST_LOCAL_MACHINE;
    item.CredentialBlob = reinterpret_cast<LPBYTE>(value.data());
    item.CredentialBlobSize = DWORD(value.size());
    return CredWriteW(&item, 0);
#elif defined(Q_OS_MACOS)
    auto query = CFDictionaryCreateMutable(nullptr, 0, &kCFTypeDictionaryKeyCallBacks,
                                           &kCFTypeDictionaryValueCallBacks);
    CFDictionarySetValue(query, kSecClass, kSecClassGenericPassword);
    CFDictionarySetValue(query, kSecAttrService, CFSTR("BuzzSetup/RPCN"));
    CFDictionarySetValue(query, kSecAttrAccount, CFSTR("RPCN"));
    OSStatus rc;
    if (op == Load) {
        CFDictionarySetValue(query, kSecReturnData, kCFBooleanTrue);
        CFTypeRef result = nullptr;
        rc = SecItemCopyMatching(query, &result);
        if (result) {
            auto bytes = static_cast<CFDataRef>(result);
            value =
                QByteArray(reinterpret_cast<const char *>(CFDataGetBytePtr(bytes)), CFDataGetLength(bytes));
            CFRelease(result);
        }
    } else if (op == Forget) {
        rc = SecItemDelete(query);
        if (rc == errSecItemNotFound)
            rc = errSecSuccess;
    } else {
        auto bytes = CFDataCreate(nullptr, reinterpret_cast<const UInt8 *>(value.constData()), value.size());
        auto update = CFDictionaryCreateMutable(nullptr, 0, &kCFTypeDictionaryKeyCallBacks,
                                                &kCFTypeDictionaryValueCallBacks);
        CFDictionarySetValue(update, kSecValueData, bytes);
        rc = SecItemUpdate(query, update);
        if (rc == errSecItemNotFound) {
            CFDictionarySetValue(query, kSecValueData, bytes);
            rc = SecItemAdd(query, nullptr);
        }
        CFRelease(bytes);
        CFRelease(update);
    }
    CFRelease(query);
    return rc == errSecSuccess;
#else
    QProcess tool;
    auto env = QProcessEnvironment::systemEnvironment();
    env.remove("LD_LIBRARY_PATH");
    tool.setProcessEnvironment(env);
    QStringList args;
    if (op == Save)
        args << "store" << "--label=BuzzSetup RPCN";
    else
        args << (op == Forget ? "clear" : "lookup");
    tool.start("/usr/bin/secret-tool", args << "application" << "BuzzSetup" << "service" << "RPCN");
    if (!tool.waitForStarted(2000))
        return false;
    if (op == Save)
        tool.write(value);
    tool.closeWriteChannel();
    if (!tool.waitForFinished(12000) || tool.exitStatus() != QProcess::NormalExit || tool.exitCode())
        return false;
    if (op == Load)
        value = tool.readAllStandardOutput().trimmed();
    return true;
#endif
}
} // namespace rpcnAccount
