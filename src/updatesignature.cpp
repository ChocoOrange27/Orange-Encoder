// SPDX-License-Identifier: GPL-3.0-only
#include "updatesignature.h"
#ifdef Q_OS_WIN
#include "../assets/update-public-key-windows.h"
#else
#include "../assets/update-public-key.h"
#endif
#include <QRegularExpression>
#ifdef Q_OS_MACOS
#include <Security/Security.h>
#elif defined(Q_OS_WIN)
#include <QCryptographicHash>
#include <windows.h>
#include <bcrypt.h>
#include <wincrypt.h>
#endif

namespace oe {
bool verifyUpdateSignature(const QString &fileName, const QByteArray &sha256, const QByteArray &signature){
    static const QRegularExpression basename(R"(\A[A-Za-z0-9][A-Za-z0-9_.-]*\z)");
    if(sha256.size()!=32||signature.size()!=384||!basename.match(fileName).hasMatch())return false;
    // Sign a single SHA256SUMS line, binding the package to its version and platform.
    const auto line=sha256.toHex()+"  "+fileName.toLatin1()+'\n';
    const auto der=QByteArray::fromBase64(updatePublicKey);
#ifdef Q_OS_MACOS
    const void *keys[]={kSecAttrKeyType,kSecAttrKeyClass};
    const void *values[]={kSecAttrKeyTypeRSA,kSecAttrKeyClassPublic};
    auto attrs=CFDictionaryCreate(nullptr,keys,values,2,nullptr,nullptr);
    auto bytes=der.toCFData();
    auto key=SecKeyCreateWithData(bytes,attrs,nullptr);
    CFRelease(bytes);
    CFRelease(attrs);
    if(!key)return false;
    auto message=line.toCFData();
    auto sig=signature.toCFData();
    const bool valid=SecKeyVerifySignature(key,kSecKeyAlgorithmRSASignatureMessagePKCS1v15SHA256,
                                           message,sig,nullptr);
    CFRelease(sig);
    CFRelease(message);
    CFRelease(key);
    return valid;
#elif defined(Q_OS_WIN)
    CERT_PUBLIC_KEY_INFO *info=nullptr;
    DWORD size=0;
    if(!CryptDecodeObjectEx(X509_ASN_ENCODING,X509_PUBLIC_KEY_INFO,reinterpret_cast<const BYTE *>(der.constData()),
                            DWORD(der.size()),CRYPT_DECODE_ALLOC_FLAG,nullptr,&info,&size))return false;
    BCRYPT_KEY_HANDLE key=nullptr;
    const auto imported=CryptImportPublicKeyInfoEx2(X509_ASN_ENCODING,info,0,nullptr,&key);
    LocalFree(info);
    if(!imported)return false;
    auto digest=QCryptographicHash::hash(line,QCryptographicHash::Sha256);
    auto sig=signature;
    BCRYPT_PKCS1_PADDING_INFO padding{BCRYPT_SHA256_ALGORITHM};
    const auto status=BCryptVerifySignature(key,&padding,reinterpret_cast<PUCHAR>(digest.data()),ULONG(digest.size()),
                                            reinterpret_cast<PUCHAR>(sig.data()),ULONG(sig.size()),BCRYPT_PAD_PKCS1);
    BCryptDestroyKey(key);
    return status==0;
#else
    return false;
#endif
}
} // namespace oe
