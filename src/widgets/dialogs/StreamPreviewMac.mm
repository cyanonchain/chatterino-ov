#include "widgets/dialogs/StreamPreviewMac.hpp"

#import <Cocoa/Cocoa.h>
#import <WebKit/WebKit.h>

#include <QPointer>
#include <QWidget>

#include <utility>

// Private WebKit SPI. An empty override drops the page CSP, which is what the
// bundled Twitch ad script needs for eval() and blob workers.
@interface WKWebViewConfiguration (ChatterinoPreviewCSP)
- (void)_setOverrideContentSecurityPolicy:(NSString *)policy;
@end

@interface ChatterinoPreviewNavigation
    : NSObject <WKNavigationDelegate, WKUIDelegate>
@property(nonatomic, copy) void (^failed)(NSString *message);
@end

@implementation ChatterinoPreviewNavigation
- (void)webView:(WKWebView *)webView
    decidePolicyForNavigationAction:(WKNavigationAction *)action
                    decisionHandler:
                        (void (^)(WKNavigationActionPolicy))decisionHandler
{
    if (!action.targetFrame)
    {
        decisionHandler(WKNavigationActionPolicyCancel);
        return;
    }
    decisionHandler(WKNavigationActionPolicyAllow);
}

- (WKWebView *)webView:(WKWebView *)webView
    createWebViewWithConfiguration:(WKWebViewConfiguration *)configuration
               forNavigationAction:(WKNavigationAction *)action
                    windowFeatures:(WKWindowFeatures *)features
{
    return nil;
}

- (void)webView:(WKWebView *)webView
    didFailProvisionalNavigation:(WKNavigation *)navigation
                       withError:(NSError *)error
{
    [self reportFailure:error];
}

- (void)webView:(WKWebView *)webView
    didFailNavigation:(WKNavigation *)navigation
            withError:(NSError *)error
{
    [self reportFailure:error];
}

- (void)webViewWebContentProcessDidTerminate:(WKWebView *)webView
{
    if (self.failed)
    {
        self.failed(@"Live preview could not open.");
    }
}

- (void)webView:(WKWebView *)webView
    requestMediaCapturePermissionForOrigin:(WKSecurityOrigin *)origin
                          initiatedByFrame:(WKFrameInfo *)frame
                                      type:(WKMediaCaptureType)type
                           decisionHandler:
                               (void (^)(WKPermissionDecision))decisionHandler
    API_AVAILABLE(macos(12.0))
{
    decisionHandler(WKPermissionDecisionDeny);
}

- (void)webView:(WKWebView *)webView
    runOpenPanelWithParameters:(WKOpenPanelParameters *)parameters
              initiatedByFrame:(WKFrameInfo *)frame
             completionHandler:(void (^)(NSArray<NSURL *> *))completionHandler
{
    completionHandler(nil);
}

- (void)reportFailure:(NSError *)error
{
    if (error.code == NSURLErrorCancelled || !self.failed)
    {
        return;
    }
    self.failed(@"Live preview could not open.");
}
@end

namespace chatterino {
namespace {

struct MacStreamPreview {
    WKWebView *__strong web = nil;
    ChatterinoPreviewNavigation *__strong delegate = nil;
    MacStreamPreviewError onError;
    bool closed = false;
};

MacStreamPreview *asPreview(void *preview)
{
    return static_cast<MacStreamPreview *>(preview);
}

}  // namespace

void *createMacStreamPreview(QWidget *surface,
                             const QString &documentStartScript,
                             MacStreamPreviewError onError)
{
    if (surface == nullptr)
    {
        return nullptr;
    }

    surface->winId();
    auto *host =
        (__bridge NSView *)reinterpret_cast<void *>(surface->winId());
    if (host == nil)
    {
        return nullptr;
    }

    auto *preview = new MacStreamPreview;
    preview->onError = std::move(onError);

    auto *configuration = [[WKWebViewConfiguration alloc] init];
    configuration.websiteDataStore =
        [WKWebsiteDataStore nonPersistentDataStore];
    configuration.preferences.javaScriptCanOpenWindowsAutomatically = NO;
    configuration.mediaTypesRequiringUserActionForPlayback =
        WKAudiovisualMediaTypeNone;
    configuration.allowsAirPlayForMediaPlayback = NO;

    // The ad script hooks Twitch workers and calls eval(). Twitch CSP blocks
    // that unless the page policy is lifted, matching the Windows preview.
    if (!documentStartScript.isEmpty() &&
        [configuration
            respondsToSelector:@selector(_setOverrideContentSecurityPolicy:)])
    {
        [configuration _setOverrideContentSecurityPolicy:@""];
        auto *script = [[WKUserScript alloc]
              initWithSource:documentStartScript.toNSString()
               injectionTime:WKUserScriptInjectionTimeAtDocumentStart
            forMainFrameOnly:YES];
        [configuration.userContentController addUserScript:script];
    }

    preview->web = [[WKWebView alloc]
        initWithFrame:NSMakeRect(0, 0, surface->width(), surface->height())
        configuration:configuration];
    preview->delegate = [[ChatterinoPreviewNavigation alloc] init];
    QPointer<QWidget> weakSurface(surface);
    MacStreamPreview *raw = preview;
    preview->delegate.failed = ^(NSString *message) {
      if (raw->closed || !weakSurface || !raw->onError)
      {
          return;
      }
      raw->onError(QString::fromNSString(message));
    };
    preview->web.navigationDelegate = preview->delegate;
    preview->web.UIDelegate = preview->delegate;
    preview->web.autoresizingMask = NSViewWidthSizable | NSViewHeightSizable;
    [host addSubview:preview->web];
    return preview;
}

void navigateMacStreamPreview(void *preview, const QString &url)
{
    auto *mac = asPreview(preview);
    if (mac == nullptr || mac->closed || mac->web == nil || url.isEmpty())
    {
        return;
    }
    auto *destination =
        [NSURL URLWithString:url.toNSString()];
    if (destination == nil)
    {
        if (mac->onError)
        {
            mac->onError(QStringLiteral("Live preview could not open."));
        }
        return;
    }
    [mac->web loadRequest:[NSURLRequest requestWithURL:destination]];
}

void resizeMacStreamPreview(void *preview, QWidget *surface)
{
    auto *mac = asPreview(preview);
    if (mac == nullptr || mac->closed || mac->web == nil || surface == nullptr)
    {
        return;
    }
    mac->web.frame =
        NSMakeRect(0, 0, surface->width(), surface->height());
}

void closeMacStreamPreview(void *preview)
{
    auto *mac = asPreview(preview);
    if (mac == nullptr)
    {
        return;
    }
    if (mac->closed)
    {
        return;
    }
    mac->closed = true;
    mac->onError = {};
    mac->delegate.failed = nil;
    mac->web.navigationDelegate = nil;
    mac->web.UIDelegate = nil;
    [mac->web stopLoading];
    [mac->web removeFromSuperview];
    mac->web = nil;
    mac->delegate = nil;
    delete mac;
}

}  // namespace chatterino
