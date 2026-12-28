// Listens to IOKit for USB devices, and to Disk Arbitration for disks.
#include "devicewatcher.h"

#include <DiskArbitration/DiskArbitration.h>
#include <IOKit/IOKitLib.h>
#include <dispatch/dispatch.h>

namespace {

constexpr int kFujiVendor = 0x04cb;

int number(io_registry_entry_t entry, CFStringRef key) {
    int value = -1;
    if (const CFTypeRef property = IORegistryEntryCreateCFProperty(entry, key, kCFAllocatorDefault, 0)) {
        if (CFGetTypeID(property) == CFNumberGetTypeID())
            CFNumberGetValue(static_cast<CFNumberRef>(property), kCFNumberIntType, &value);
        CFRelease(property);
    }
    return value;
}

// The first Fujifilm device in the registry, to be released; 0 without one.
io_service_t fujiService() {
    io_iterator_t devices = 0;
    if (IOServiceGetMatchingServices(kIOMainPortDefault, IOServiceMatching("IOUSBHostDevice"), &devices) != KERN_SUCCESS)
        return 0;
    io_service_t found = 0;
    while (const io_service_t device = IOIteratorNext(devices)) {
        if (number(device, CFSTR("idVendor")) == kFujiVendor) {
            found = device;
            break;
        }
        IOObjectRelease(device);
    }
    IOObjectRelease(devices);
    return found;
}

// A notification only comes again once everything it was about is taken out.
void drain(io_iterator_t iterator) {
    while (const io_object_t object = IOIteratorNext(iterator))
        IOObjectRelease(object);
}

// Which device or disk it was doesn't matter, the app looks at everything
// again. These run on a queue of their own, so they work whatever kind of
// event loop Qt has.
void tell(void *watcher) {
    QMetaObject::invokeMethod(static_cast<DeviceWatcher *>(watcher), &DeviceWatcher::changed, Qt::QueuedConnection);
}

void usbChanged(void *watcher, io_iterator_t iterator) {
    drain(iterator);
    tell(watcher);
}

void diskChanged(DADiskRef, CFArrayRef, void *watcher) { tell(watcher); }

void diskGone(DADiskRef, void *watcher) { tell(watcher); }

} // namespace

struct DeviceWatcher::Watch {
    dispatch_queue_t queue = nullptr;
    IONotificationPortRef port = nullptr;
    io_iterator_t arrived = 0;
    io_iterator_t left = 0;
    DASessionRef disks = nullptr;
};

DeviceWatcher::DeviceWatcher(QObject *parent) : QObject(parent), m_watch(new Watch) {
    m_watch->queue = dispatch_queue_create("io.github.toldenburger.filmdial.devices", DISPATCH_QUEUE_SERIAL);

    m_watch->port = IONotificationPortCreate(kIOMainPortDefault);
    if (m_watch->port) {
        // An interface arrives a little after its device, and only it says
        // which mode the camera is in.
        if (IOServiceAddMatchingNotification(m_watch->port, kIOFirstMatchNotification, IOServiceMatching("IOUSBHostInterface"),
                                             usbChanged, this, &m_watch->arrived) == KERN_SUCCESS)
            drain(m_watch->arrived);
        if (IOServiceAddMatchingNotification(m_watch->port, kIOTerminatedNotification, IOServiceMatching("IOUSBHostDevice"),
                                             usbChanged, this, &m_watch->left) == KERN_SUCCESS)
            drain(m_watch->left);
        IONotificationPortSetDispatchQueue(m_watch->port, m_watch->queue);
    }

    // A disk's path changes as it's mounted and unmounted.
    m_watch->disks = DASessionCreate(kCFAllocatorDefault);
    if (m_watch->disks) {
        const void *path = kDADiskDescriptionVolumePathKey;
        const CFArrayRef keys = CFArrayCreate(kCFAllocatorDefault, &path, 1, &kCFTypeArrayCallBacks);
        DARegisterDiskDescriptionChangedCallback(m_watch->disks, nullptr, keys, diskChanged, this);
        DARegisterDiskDisappearedCallback(m_watch->disks, nullptr, diskGone, this);
        CFRelease(keys);
        DASessionSetDispatchQueue(m_watch->disks, m_watch->queue);
    }
}

DeviceWatcher::~DeviceWatcher() {
    if (m_watch->port)
        IONotificationPortSetDispatchQueue(m_watch->port, nullptr);
    if (m_watch->disks)
        DASessionSetDispatchQueue(m_watch->disks, nullptr);
    // One that is running still has this watcher.
    dispatch_sync_f(m_watch->queue, nullptr, [](void *) {});
    if (m_watch->arrived)
        IOObjectRelease(m_watch->arrived);
    if (m_watch->left)
        IOObjectRelease(m_watch->left);
    if (m_watch->port)
        IONotificationPortDestroy(m_watch->port);
    if (m_watch->disks)
        CFRelease(m_watch->disks);
    dispatch_release(m_watch->queue);
}

DeviceWatcher::CameraMode DeviceWatcher::connectedMode() {
    const io_service_t device = fujiService();
    if (!device)
        return CameraMode::None;
    CameraMode mode = CameraMode::None;
    io_iterator_t below = 0;
    if (IORegistryEntryCreateIterator(device, kIOServicePlane, kIORegistryIterateRecursively, &below) == KERN_SUCCESS) {
        while (const io_registry_entry_t entry = IOIteratorNext(below)) {
            if (mode == CameraMode::None && IOObjectConformsTo(entry, "IOUSBHostInterface")) {
                const int cls = number(entry, CFSTR("bInterfaceClass"));
                mode = cls == 6 ? CameraMode::Ptp : cls == 8 ? CameraMode::CardReader : CameraMode::None;
            }
            IOObjectRelease(entry);
        }
        IOObjectRelease(below);
    }
    IOObjectRelease(device);
    return mode;
}

// The registry gives everything that arrives a number it never uses again.
QString DeviceWatcher::connectedDevice() {
    const io_service_t device = fujiService();
    if (!device)
        return {};
    uint64_t id = 0;
    IORegistryEntryGetRegistryEntryID(device, &id);
    IOObjectRelease(device);
    return QString::number(id);
}
