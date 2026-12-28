// SPDX-License-Identifier: GPL-3.0-only
#pragma once
#include <QNetworkReply>

namespace oe::updates {
inline bool trustedRedirect(const QUrl &url){
    const auto host=url.host();
    return url.scheme()=="https" && url.port(443)==443 && url.userInfo().isEmpty()
        && (host=="github.com" || host=="api.github.com" || host=="release-assets.githubusercontent.com"
            || host=="objects.githubusercontent.com");
}
inline QNetworkRequest request(const QUrl &url,int timeoutMs){
    QNetworkRequest req(url);
    req.setRawHeader("User-Agent","Orange-Encoder-Updater");
    req.setAttribute(QNetworkRequest::RedirectPolicyAttribute,QNetworkRequest::UserVerifiedRedirectPolicy);
    req.setAttribute(QNetworkRequest::CookieLoadControlAttribute,QNetworkRequest::Manual);
    req.setAttribute(QNetworkRequest::CookieSaveControlAttribute,QNetworkRequest::Manual);
    req.setMaximumRedirectsAllowed(5);
    req.setTransferTimeout(timeoutMs);
    return req;
}
inline QString error(QNetworkReply *reply,bool feed=false){
    const int status=reply->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt();
    if(status==403||status==429)return "GitHub 暂时限制了请求，请稍后再试。";
    if(!feed&&(reply->error()==QNetworkReply::ConnectionRefusedError||
               reply->error()==QNetworkReply::HostNotFoundError))
        return "无法连接 GitHub 附件服务。请检查网络、代理和 hosts 中的 release-assets.githubusercontent.com 设置后重试。";
    if(status&&status!=200&&status!=206)return QString("GitHub 返回 HTTP %1，请稍后重试。").arg(status);
    if(reply->error()==QNetworkReply::SslHandshakeFailedError)
        return "无法建立与 GitHub 的安全连接，请检查系统时间、网络和证书。";
    if(reply->error()==QNetworkReply::TimeoutError||reply->error()==QNetworkReply::OperationCanceledError)
        return "连接 GitHub 超时，请检查网络后重试。";
    return "连接 GitHub 失败或下载中断，请检查网络后重试。";
}
} // namespace oe::updates
