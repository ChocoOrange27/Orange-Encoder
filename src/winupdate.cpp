// SPDX-License-Identifier: GPL-3.0-only
#include "winupdate.h"
#include <QCoreApplication>
#include <QCryptographicHash>
#include <QDir>
#include <QFileInfo>
#include <QRegularExpression>
#include <QScopeGuard>
#include <QVersionNumber>
#include <qt_windows.h>
#include <shellapi.h>
#include <shobjidl.h>
#include <wrl/client.h>

namespace oe {
namespace {
struct ComApartment {
    const HRESULT result=CoInitializeEx(nullptr,COINIT_APARTMENTTHREADED|COINIT_DISABLE_OLE1DDE);
    ~ComApartment(){if(SUCCEEDED(result))CoUninitialize();}
};

bool matchesDigest(HANDLE file,const QByteArray &expected){
    BY_HANDLE_FILE_INFORMATION info{};
    if(!GetFileInformationByHandle(file,&info)||(info.dwFileAttributes&FILE_ATTRIBUTE_REPARSE_POINT)
       ||info.nNumberOfLinks!=1||expected.size()!=32)return false;
    QCryptographicHash hash(QCryptographicHash::Sha256);
    char data[64*1024];
    DWORD count;
    while(ReadFile(file,data,sizeof(data),&count,nullptr)){
        if(!count)return hash.result()==expected;
        hash.addData(QByteArrayView(data,count));
    }
    return false;
}
}

bool isWindowsInstallation(){
    // Query only. Running a portable copy must never create an uninstall key.
    constexpr auto key=LR"(Software\Microsoft\Windows\CurrentVersion\Uninstall\OrangeEncoder)";
    wchar_t directory[32768]{};
    DWORD size=sizeof(directory);
    if(RegGetValueW(HKEY_CURRENT_USER,key,L"InstallLocation",RRF_RT_REG_SZ|RRF_SUBKEY_WOW6464KEY,
                    nullptr,directory,&size)!=ERROR_SUCCESS)return false;
    const auto location=QDir::fromNativeSeparators(QString::fromWCharArray(directory));
    if(!QDir::isAbsolutePath(location))return false;
    const QFileInfo app(QCoreApplication::applicationFilePath());
    const QFileInfo remover(QDir(location).filePath("Uninstall Orange Encoder.exe"));
    return app.isFile()&&!app.isSymLink()&&app.fileName().compare("OrangeEncoder.exe",Qt::CaseInsensitive)==0
        &&remover.isFile()&&!remover.isSymLink()
        &&!app.canonicalPath().isEmpty()&&app.canonicalPath().compare(remover.canonicalPath(),Qt::CaseInsensitive)==0;
}

QString markWindowsDownload(const QString &path,const QUrl &url){
    ComApartment com;
    if(FAILED(com.result))return "无法初始化 Windows 下载检查。";
    static constexpr GUID client={0x416779ec,0xd070,0x43a0,{0x9d,0x87,0x1e,0x8d,0x6f,0xd7,0x53,0xb1}};
    Microsoft::WRL::ComPtr<IAttachmentExecute> attachment;
    const auto file=QDir::toNativeSeparators(path).toStdWString();
    const auto source=url.toString(QUrl::FullyEncoded).toStdWString();
    if(FAILED(CoCreateInstance(CLSID_AttachmentServices,nullptr,CLSCTX_INPROC_SERVER,
                               IID_IAttachmentExecute,reinterpret_cast<void **>(attachment.GetAddressOf())))
       ||FAILED(attachment->SetClientGuid(client))||FAILED(attachment->SetLocalPath(file.c_str()))
       ||FAILED(attachment->SetSource(source.c_str()))||attachment->Save()!=S_OK)
        return "更新包未通过 Windows 下载检查，已停止更新。";
    return {};
}

QString installWindowsUpdate(const QString &path,const QByteArray &sha256){
    if(!isWindowsInstallation())return "安装目录已改变，请重新检查更新。";
    const QFileInfo setup(path);
    static const QRegularExpression name(R"(\AOrange-Encoder-([0-9]+\.[0-9]+\.[0-9]+)-windows-x64-setup\.exe\z)");
    const auto match=name.match(setup.fileName());
    if(!setup.isAbsolute()||!setup.isFile()||!match.hasMatch()||
       QVersionNumber::fromString(match.captured(1))<=QVersionNumber::fromString(QCoreApplication::applicationVersion()))
        return "安装包与当前版本不匹配，请重新检查更新。";

    ComApartment com;
    if(FAILED(com.result))return "无法初始化 Windows 安装服务。";
    const auto file=QDir::toNativeSeparators(path).toStdWString();
    const auto directory=QDir::toNativeSeparators(setup.absolutePath()).toStdWString();
    // Pin the target across the Windows confirmation prompt. NSIS requires
    // /D= last and unquoted, including for a path containing spaces. The
    // installer checks this directory against HKCU again before writing.
    const auto arguments=(QStringLiteral("/UPDATE /D=")+
                          QDir::toNativeSeparators(QCoreApplication::applicationDirPath())).toStdWString();
    // Attachment services can replace or delete a download. Re-hash it and
    // deny writes and deletion until the shell has launched the installer.
    HANDLE handle=CreateFileW(file.c_str(),GENERIC_READ,FILE_SHARE_READ,nullptr,OPEN_EXISTING,
                              FILE_FLAG_OPEN_REPARSE_POINT|FILE_FLAG_SEQUENTIAL_SCAN,nullptr);
    if(handle==INVALID_HANDLE_VALUE)return "无法读取安装包，请重新下载。";
    const auto close=qScopeGuard([handle]{CloseHandle(handle);});
    if(!matchesDigest(handle,sha256))return "安装包校验失败，请重新下载。";

    SHELLEXECUTEINFOW launch{};
    launch.cbSize=sizeof(launch);
    launch.fMask=SEE_MASK_NOASYNC|SEE_MASK_NOCLOSEPROCESS;
    launch.lpVerb=L"open";
    launch.lpFile=file.c_str();
    launch.lpParameters=arguments.c_str();
    launch.lpDirectory=directory.c_str();
    launch.nShow=SW_SHOWNORMAL;
    if(!ShellExecuteExW(&launch)){
        if(GetLastError()==ERROR_CANCELLED)return "已取消安装更新。";
        return "无法启动 Windows 安装程序，请稍后重试。";
    }
    if(!launch.hProcess)return "无法确认安装程序已启动，请手动更新。";
    CloseHandle(launch.hProcess);
    return {};
}
} // namespace oe
