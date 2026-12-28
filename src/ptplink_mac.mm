// PTP through ImageCaptureCore, macOS' own way to a camera.
//
// A daemon of the system's, ptpcamerad, takes every PTP camera as it's plugged
// in and keeps its session open, so libusb is refused the interface. Stopping
// the daemon doesn't help for long, since launchd starts it again, and isn't
// ours to do. ICCameraDevice instead takes any PTP command, the vendor's own
// too, and has the daemon pass it on. That this works for Fujifilm's recipe and
// RAW conversion commands was found by vekaev/fuji-recipes,
// volodymyrsmirnov/x100vi-skill and AntApper/FujiRecipesMac.
#include "ptplink.h"

#include <QCoreApplication>
#include <QObject>
#include <QThreadPool>

#include <chrono>
#include <condition_variable>
#include <mutex>
#include <utility>

#include <pthread.h>
#include <unistd.h>

#import <Foundation/Foundation.h>
#import <ImageCaptureCore/ImageCaptureCore.h>

#include "devicewatcher.h"

namespace {

constexpr int kFujiVendor = 0x04cb;
constexpr int kFindMs = 15000;
constexpr int kOpenMs = 30000;
constexpr int kCloseMs = 5000;
// The camera is refused while macOS still lists what's on its card.
constexpr NSInteger kStillListing = -9954;  // ICReturnDeviceIsBusyEnumerating
constexpr int kListingMs = 120000;
constexpr int kListingWaitMs = 700;
// The timeouts callers give are for each USB transfer. Here the answer comes
// in one go, after everything macOS itself asks the camera meanwhile.
constexpr int kCommandMs = 30000;
constexpr int kFileMs = 300000;
constexpr int kPiece = 1 << 20;

// Guards what the callbacks below set, and wakes whoever waits for it.
std::mutex guard;
std::condition_variable changed;

template <typename Change> void set(Change change) {
    {
        const std::lock_guard lock(guard);
        change();
    }
    changed.notify_all();
}

// Waits until done(), which is asked with the guard held. ImageCaptureCore
// calls back through the main run loop. The app's turns by itself; the main
// thread waiting here (`filmdial convert`) has to turn it.
template <typename Done> bool waitFor(Done done, int milliseconds) {
    const auto end = std::chrono::steady_clock::now() + std::chrono::milliseconds(milliseconds);
    if (!pthread_main_np()) {
        std::unique_lock lock(guard);
        return changed.wait_until(lock, end, done);
    }
    for (;;) {
        {
            const std::lock_guard lock(guard);
            if (done())
                return true;
        }
        if (std::chrono::steady_clock::now() >= end)
            return false;
        @autoreleasepool {
            if (CFRunLoopRunInMode(kCFRunLoopDefaultMode, 0.02, true) == kCFRunLoopRunFinished)
                usleep(20000);
        }
    }
}

void onMain(dispatch_block_t block) {
    if (pthread_main_np())
        block();
    else
        dispatch_async(dispatch_get_main_queue(), block);
}

} // namespace

// The cameras macOS has announced. One browser for the life of the app: a
// second one isn't told of a camera that's already there.
@interface FilmdialCameras : NSObject <ICDeviceBrowserDelegate, ICCameraDeviceDelegate>
@end

@implementation FilmdialCameras {
    ICDeviceBrowser *_browser;
    NSMutableArray<ICCameraDevice *> *_cameras;
}

+ (FilmdialCameras *)shared {
    static FilmdialCameras *shared = [[FilmdialCameras alloc] init];
    return shared;
}

- (instancetype)init {
    if ((self = [super init])) {
        _cameras = [NSMutableArray array];
        onMain(^{
            self->_browser = [[ICDeviceBrowser alloc] init];
            self->_browser.delegate = self;
            self->_browser.browsedDeviceTypeMask =
                static_cast<ICDeviceTypeMask>(ICDeviceTypeMaskCamera | ICDeviceLocationTypeMaskLocal);
            [self->_browser start];
        });
    }
    return self;
}

// These two are asked with the guard held.
- (ICCameraDevice *)camera {
    return _cameras.firstObject;
}
- (BOOL)has:(ICCameraDevice *)camera {
    return [_cameras indexOfObjectIdenticalTo:camera] != NSNotFound;
}

- (void)deviceBrowser:(ICDeviceBrowser *)browser didAddDevice:(ICDevice *)device moreComing:(BOOL)more {
    // A camera that is a disk shows up here too, and takes no PTP.
    if (device.usbVendorID != kFujiVendor || ![device isKindOfClass:[ICCameraDevice class]]
        || ![device.transportType isEqualToString:ICTransportTypeUSB])
        return;
    set([&] { [self->_cameras addObject:(ICCameraDevice *)device]; });
}
- (void)deviceBrowser:(ICDeviceBrowser *)browser didRemoveDevice:(ICDevice *)device moreGoing:(BOOL)more {
    [self didRemoveDevice:device];
}
- (void)didRemoveDevice:(ICDevice *)device {
    set([&] { [self->_cameras removeObjectIdenticalTo:(ICCameraDevice *)device]; });
}

// The rest has to be there, but what it tells isn't needed.
- (void)device:(ICDevice *)device didOpenSessionWithError:(NSError *)error {}
- (void)device:(ICDevice *)device didCloseSessionWithError:(NSError *)error {}
- (void)cameraDevice:(ICCameraDevice *)camera didAddItems:(NSArray<ICCameraItem *> *)items {}
- (void)cameraDevice:(ICCameraDevice *)camera didRemoveItems:(NSArray<ICCameraItem *> *)items {}
- (void)cameraDevice:(ICCameraDevice *)camera didRenameItems:(NSArray<ICCameraItem *> *)items {}
- (void)cameraDevice:(ICCameraDevice *)camera
    didReceiveThumbnail:(CGImageRef)thumbnail
                forItem:(ICCameraItem *)item
                  error:(NSError *)error {}
- (void)cameraDevice:(ICCameraDevice *)camera
    didReceiveMetadata:(NSDictionary *)metadata
               forItem:(ICCameraItem *)item
                 error:(NSError *)error {}
- (void)cameraDevice:(ICCameraDevice *)camera didReceivePTPEvent:(NSData *)event {}
- (void)cameraDeviceDidChangeCapability:(ICCameraDevice *)camera {}
- (void)cameraDeviceDidRemoveAccessRestriction:(ICDevice *)device {}
- (void)cameraDeviceDidEnableAccessRestriction:(ICDevice *)device {}
- (void)deviceDidBecomeReadyWithCompleteContentCatalog:(ICCameraDevice *)device {}

@end

namespace {

// What a callback answers. Shared with it, since it can come after the wait
// for it was given up.
struct Answer {
    bool done = false;
    NSData *data = nil;
    NSData *response = nil;
    NSError *error = nil;
};

// A copy of what has come so far, so nothing after it holds up the callbacks.
Answer taken(const std::shared_ptr<Answer> &answer) {
    const std::lock_guard lock(guard);
    return *answer;
}

QString reason(NSError *error) {
    return error ? QString("%1 (%2)").arg(QString::fromNSString(error.localizedDescription)).arg(error.code) : QString();
}

class ImageCaptureLink : public PtpLink {
public:
    ~ImageCaptureLink() override { close(); }
    bool open(QString *error) override;
    bool keepsSession() const override { return true; }
    quint16 transaction(quint16 op, const QList<quint32> &params, const QByteArray *out, QByteArray *in,
                        const Sink &sink, unsigned timeout) override;

private:
    void close();
    std::shared_ptr<Answer> openSession(ICCameraDevice *camera);

    ICCameraDevice *m_camera = nil;
    quint32 m_transaction = 0;
};

std::shared_ptr<Answer> ImageCaptureLink::openSession(ICCameraDevice *camera) {
    const auto answer = std::make_shared<Answer>();
    onMain(^{
        camera.delegate = FilmdialCameras.shared;
        [camera requestOpenSessionWithOptions:nil
                                   completion:^(NSError *error) {
                                       set([&] {
                                           answer->error = error;
                                           answer->done = true;
                                       });
                                   }];
    });
    return answer;
}

bool ImageCaptureLink::open(QString *error) {
    @autoreleasepool {
        // Asked of USB itself, so without a camera there's nothing to wait for.
        if (DeviceWatcher::fujiDevice().isEmpty()) {
            *error = QObject::tr("No Fujifilm camera found on USB");
            return false;
        }
        FilmdialCameras *cameras = FilmdialCameras.shared;
        ICCameraDevice *camera = nil;
        waitFor([&] { return (camera = [cameras camera]) != nil; }, kFindMs);
        if (!camera) {
            *error = QObject::tr("macOS sees the camera but doesn't hand it over. Close other apps that use it, such as Photos, Image Capture or X RAW STUDIO, and plug the camera in again.");
            return false;
        }
        const auto end = std::chrono::steady_clock::now() + std::chrono::milliseconds(kListingMs);
        for (;;) {
            const auto pending = openSession(camera);
            waitFor([&] { return pending->done || ![cameras has:camera]; }, kOpenMs);
            const Answer answer = taken(pending);
            // Open already counts: the session is the daemon's, not ours.
            if (answer.done && (!answer.error || camera.hasOpenSession)) {
                m_camera = camera;
                return true;
            }
            if (answer.error.code != kStillListing || std::chrono::steady_clock::now() >= end) {
                *error = QObject::tr("macOS couldn't open the camera: %1. Close other apps that use it, such as Photos, Image Capture or X RAW STUDIO, and plug the camera in again.")
                             .arg(answer.error ? reason(answer.error) : QStringLiteral("no answer"));
                return false;
            }
            usleep(kListingWaitMs * 1000);
        }
    }
}

void ImageCaptureLink::close() {
    ICCameraDevice *const camera = std::exchange(m_camera, nil);
    if (!camera)
        return;
    const auto answer = std::make_shared<Answer>();
    onMain(^{
        [camera requestCloseSessionWithOptions:nil
                                    completion:^(NSError *) {
                                        set([&] { answer->done = true; });
                                    }];
    });
    // Waited for, so the next job doesn't open a session that is closing.
    FilmdialCameras *cameras = FilmdialCameras.shared;
    waitFor([&] { return answer->done || ![cameras has:camera]; }, kCloseMs);
}

quint16 ImageCaptureLink::transaction(quint16 op, const QList<quint32> &params, const QByteArray *out, QByteArray *in,
                                      const Sink &sink, unsigned timeout) {
    @autoreleasepool {
        m_usbError.clear();
        // macOS gives commands numbers of its own, so the answer is known by
        // its callback and not by this one.
        const QByteArray command = container(kCommand, op, ++m_transaction, params);
        NSData *const bytes = [NSData dataWithBytes:command.constData() length:NSUInteger(command.size())];
        NSData *const sent = out ? [NSData dataWithBytes:out->constData() length:NSUInteger(out->size())] : nil;
        const auto pending = std::make_shared<Answer>();
        ICCameraDevice *const camera = m_camera;
        onMain(^{
            [camera requestSendPTPCommand:bytes
                                  outData:sent
                               completion:^(NSData *data, NSData *response, NSError *error) {
                                   set([&] {
                                       pending->data = data;
                                       pending->response = response;
                                       pending->error = error;
                                       pending->done = true;
                                   });
                               }];
        });
        FilmdialCameras *cameras = FilmdialCameras.shared;
        // More than the usual time is only asked for with whole files.
        const int patience = timeout > 10000 ? kFileMs : kCommandMs;
        waitFor([&] { return pending->done || ![cameras has:camera]; }, patience);

        const Answer answer = taken(pending);
        if (!answer.done) {
            m_usbError = QStringLiteral(": no answer");
            return 0;
        }
        const quint16 code = responseCode(QByteArray(static_cast<const char *>(answer.response.bytes),
                                                     qsizetype(answer.response.length)));
        if (code == 0) {
            m_usbError = answer.error ? ": " + reason(answer.error) : QString();
            return 0;
        }
        const char *data = static_cast<const char *>(answer.data.bytes);
        const qsizetype size = qsizetype(answer.data.length);
        if (sink) {
            for (qsizetype start = 0; start < size; start += kPiece)
                if (!sink(data + start, int(qMin<qsizetype>(kPiece, size - start))))
                    return 0;
        } else if (in) {
            in->append(data, size);
        }
        return code;
    }
}

} // namespace

std::unique_ptr<PtpLink> PtpLink::create() { return std::make_unique<ImageCaptureLink>(); }

void PtpLink::waitForDone(QThreadPool &pool) {
    while (!pool.waitForDone(20))
        QCoreApplication::processEvents(QEventLoop::ExcludeUserInputEvents);
}
