/* Reads the sensors through public APIs, with no administrator rights. Temperatures are missing on
 * purpose: macOS only offers them through private APIs that any update can break. */
#import "mac.h"
#import <IOKit/IOKitLib.h>
#import <IOKit/ps/IOPowerSources.h>
#import <IOKit/ps/IOPSKeys.h>
#import <SystemConfiguration/SystemConfiguration.h>
#include "sysdata.h"
#include <arpa/inet.h>
#include <mach/mach.h>
#include <mach/processor_set.h>
#include <net/if.h>
#include <net/route.h>
#include <netinet/in.h>
#include <netinet/ip.h>
#include <netinet/ip_icmp.h>
#include <sys/mount.h>
#include <sys/socket.h>
#include <sys/sysctl.h>

static mach_port_t host;
static double memory;                   /* bytes installed */

/* ------------------------------ CPU and memory ------------------------------ */

static void readCpu(Sensors *s) {
    static uint32_t prev[MAX_CORES][CPU_STATE_MAX];
    static processor_set_name_t all;
    natural_t n = 0;
    processor_info_array_t info;
    mach_msg_type_number_t size;
    s->nCores = 0;
    if (host_processor_info(host, PROCESSOR_CPU_LOAD_INFO, &n, &info, &size) == KERN_SUCCESS) {
        const processor_cpu_load_info_t now = (processor_cpu_load_info_t)info;
        s->nCores = n > MAX_CORES ? MAX_CORES : (int)n;
        for (int c = 0; c < s->nCores; c++) for (int i = 0; i < CPU_STATE_MAX; i++) {
            const uint32_t spent = now[c].cpu_ticks[i] - prev[c][i];  /* the counters start again at 2^32 */
            prev[c][i] = now[c].cpu_ticks[i];
            s->coreTotal[c] += spent; s->cpuTotal += spent;
            if (i == CPU_STATE_IDLE) { s->coreIdle[c] += spent; s->cpuIdle += spent; }
        }
        vm_deallocate(mach_task_self(), (vm_address_t)info, size * sizeof *info);
    }
    struct processor_set_load_info load;
    size = PROCESSOR_SET_LOAD_INFO_COUNT;
    if ((all || processor_set_default(host, &all) == KERN_SUCCESS) &&
        processor_set_statistics(all, PROCESSOR_SET_LOAD_INFO, (processor_set_info_t)&load, &size) == KERN_SUCCESS) {
        s->processes = (unsigned)load.task_count;
        s->threads = (unsigned)load.thread_count;
    }
}

/* The same as "Memory Used" in Activity Monitor */
static void readMemory(Sensors *s) {
    vm_statistics64_data_t m;
    mach_msg_type_number_t n = HOST_VM_INFO64_COUNT;
    s->ramTotal = 0;
    if (host_statistics64(host, HOST_VM_INFO64, (host_info64_t)&m, &n) != KERN_SUCCESS) return;
    s->ramUsed = ((double)m.internal_page_count - m.purgeable_count + m.wire_count + m.compressor_page_count) * vm_kernel_page_size;
    s->ramTotal = memory;
}

/* --------------------------------- GPU --------------------------------- */

static NSString *nameOf(io_object_t gpu) {
    id name = CFBridgingRelease(IORegistryEntrySearchCFProperty(gpu, kIOServicePlane, CFSTR("model"), NULL, kIORegistryIterateRecursively | kIORegistryIterateParents));
    if ([name isKindOfClass:NSData.class]) name = [[NSString alloc] initWithData:name encoding:NSUTF8StringEncoding];
    return [name isKindOfClass:NSString.class] ? [name stringByTrimmingCharactersInSet:NSCharacterSet.controlCharacterSet] : @"";
}

/* With several GPUs, the busiest one */
static void readGpu(Sensors *s) {
    io_iterator_t all;
    s->gpu = -1;
    s->vramTotal = 0;
    if (IOServiceGetMatchingServices(kIOMainPortDefault, IOServiceMatching("IOAccelerator"), &all) != KERN_SUCCESS) return;
    for (io_object_t g; (g = IOIteratorNext(all)); IOObjectRelease(g)) {
        NSDictionary *d = CFBridgingRelease(IORegistryEntryCreateCFProperty(g, CFSTR("PerformanceStatistics"), NULL, 0));
        if (![d isKindOfClass:NSDictionary.class]) continue;
        NSNumber *usage = d[@"Device Utilization %"], *shared = d[@"In use system memory"];
        if (!usage || usage.floatValue / 100 <= s->gpu) continue;
        s->gpu = usage.floatValue / 100;
        if (!toWide(s->gpuName, 48, nameOf(g).uppercaseString.UTF8String)) s->gpuName[0] = 0;
        s->vramUsed = shared.doubleValue;
        s->vramTotal = shared ? memory : 0;     /* the GPU shares the memory of the Mac */
    }
    IOObjectRelease(all);
}

/* --------------------------------- Network --------------------------------- */

static int linkOf(NSString *interface) {
    int link = LINK_OTHER;
    NSArray *all = CFBridgingRelease(SCNetworkInterfaceCopyAll());
    for (id i in all) {
        SCNetworkInterfaceRef n = (__bridge SCNetworkInterfaceRef)i;
        if (![interface isEqual:(__bridge NSString *)SCNetworkInterfaceGetBSDName(n)]) continue;
        NSString *type = (__bridge NSString *)SCNetworkInterfaceGetInterfaceType(n);
        if ([type isEqual:(__bridge NSString *)kSCNetworkInterfaceTypeIEEE80211]) link = LINK_WIFI;
        else if ([type isEqual:(__bridge NSString *)kSCNetworkInterfaceTypeEthernet]) link = LINK_WIRED;
    }
    return link;
}

static void readNetwork(Sensors *s) {
    static SCDynamicStoreRef store;
    if (!store) store = SCDynamicStoreCreate(NULL, CFSTR("AsciiDesk"), NULL, NULL);
    NSString *name = nil;               /* the interface that reaches the internet */
    for (NSString *key in @[@"State:/Network/Global/IPv4", @"State:/Network/Global/IPv6"]) {
        if (name || !store) break;
        NSDictionary *d = CFBridgingRelease(SCDynamicStoreCopyValue(store, (__bridge CFStringRef)key));
        name = d[(__bridge NSString *)kSCDynamicStorePropNetPrimaryInterface];
    }
    const unsigned id = name ? if_nametoindex(name.UTF8String) : 0;
    s->online = 0;
    if (!id) return;
    int query[] = {CTL_NET, PF_ROUTE, 0, 0, NET_RT_IFLIST2, (int)id};
    size_t n = 0;
    if (sysctl(query, 6, NULL, &n, NULL, 0) || !n) return;
    NSMutableData *d = [NSMutableData dataWithLength:n];
    if (sysctl(query, 6, d.mutableBytes, &n, NULL, 0)) return;
    for (const char *p = d.bytes, *end = p + n; p < end; p += ((const struct if_msghdr *)p)->ifm_msglen) {
        const struct if_msghdr2 *m = (const struct if_msghdr2 *)p;
        if (m->ifm_type != RTM_IFINFO2 || m->ifm_index != id) continue;
        if (s->netId != id) s->link = linkOf(name);
        s->online = 1;
        s->netId = id;
        s->netIn = (double)m->ifm_data.ifi_ibytes;
        s->netOut = (double)m->ifm_data.ifi_obytes;
        return;
    }
}

int ping(const wchar_t *address) {
    static uint16_t sequence;
    char text[64];
    struct sockaddr_in to = {.sin_len = sizeof to, .sin_family = AF_INET};
    if (!toUtf8(text, sizeof text, address) || inet_pton(AF_INET, text, &to.sin_addr) != 1) return PING_SKIPPED;
    const int s = socket(AF_INET, SOCK_DGRAM, IPPROTO_ICMP);  /* this kind needs no administrator rights */
    if (s < 0) return PING_SKIPPED;
    struct icmp hello = {.icmp_type = ICMP_ECHO};
    hello.icmp_seq = htons(++sequence);
    const uint16_t *w = (const uint16_t *)&hello;
    uint32_t sum = 0;
    for (int i = 0; i < ICMP_MINLEN / 2; i++) sum += w[i];
    sum = (sum >> 16) + (sum & 0xFFFF);
    hello.icmp_cksum = (uint16_t)~(sum + (sum >> 16));

    int ms = PING_LOST;
    const double start = seconds();
    if (!connect(s, (struct sockaddr *)&to, sizeof to) && send(s, &hello, ICMP_MINLEN, 0) == ICMP_MINLEN) {
        for (double left; ms < 0 && (left = 0.9 - (seconds() - start)) > 0; ) {
            const struct timeval t = {0, (int)(left * 1e6) + 1};
            uint8_t reply[128];
            setsockopt(s, SOL_SOCKET, SO_RCVTIMEO, &t, sizeof t);
            const ssize_t n = recv(s, reply, sizeof reply, 0);
            const size_t header = n > 0 ? (size_t)(reply[0] & 15) * 4 : 0;
            if (n <= 0 || (size_t)n < header + ICMP_MINLEN) continue;
            struct icmp r;
            memcpy(&r, reply + header, ICMP_MINLEN);
            if (r.icmp_type == ICMP_ECHOREPLY && r.icmp_seq == hello.icmp_seq) ms = (int)((seconds() - start) * 1000 + 0.5);
        }
    }
    close(s);
    return ms;
}

/* ---------------------------- Disk, battery, uptime ---------------------------- */

wchar_t driveLetter(const wchar_t *drive) { (void)drive; return 0; }

static void readBattery(Sensors *s) {
    s->battery = -1;
    id info = CFBridgingRelease(IOPSCopyPowerSourcesInfo());
    if (!info) return;
    NSArray *all = CFBridgingRelease(IOPSCopyPowerSourcesList((__bridge CFTypeRef)info));
    for (id i in all) {
        NSDictionary *d = (__bridge NSDictionary *)IOPSGetPowerSourceDescription((__bridge CFTypeRef)info, (__bridge CFTypeRef)i);
        const double max = [d[@kIOPSMaxCapacityKey] doubleValue];
        if (![d[@kIOPSTypeKey] isEqual:@kIOPSInternalBatteryType] || max <= 0) continue;
        s->battery = (float)([d[@kIOPSCurrentCapacityKey] doubleValue] / max);
        s->onPower = [d[@kIOPSPowerSourceStateKey] isEqual:@kIOPSACPowerValue];
        s->charging = [d[@kIOPSIsChargingKey] boolValue];
        NSNumber *left = d[@kIOPSTimeToEmptyKey];
        s->batteryMinutes = left && left.intValue > 0 ? left.intValue : -1;
    }
}

static void readRest(Sensors *s) {
    struct statfs f;
    s->diskTotal = 0;
    if (!statfs("/", &f)) {
        s->diskFree = (double)f.f_bavail * f.f_bsize;
        s->diskTotal = (double)f.f_blocks * f.f_bsize;
    }
    readBattery(s);
    s->uptime = seconds();              /* it counts from the last start */
}

/* -------------------------------------------------------------------------- */

void sensorsStart(void) {
    uint64_t bytes = 0;
    size_t n = sizeof bytes;
    host = mach_host_self();
    if (!sysctlbyname("hw.memsize", &bytes, &n, NULL, 0)) memory = (double)bytes;
}

void sensorsRead(Sensors *s, const wchar_t *drive) {
    (void)drive;                        /* macOS has no drive letters: always the startup disk */
    @autoreleasepool {
        readCpu(s);
        readMemory(s);
        readGpu(s);
        readNetwork(s);
        readRest(s);
    }
}

void sensorsReport(FILE *f) {
    @autoreleasepool {
        io_iterator_t all;
        if (IOServiceGetMatchingServices(kIOMainPortDefault, IOServiceMatching("IOAccelerator"), &all) == KERN_SUCCESS) {
            for (io_object_t g; (g = IOIteratorNext(all)); IOObjectRelease(g)) {
                wchar_t name[64];
                NSDictionary *d = CFBridgingRelease(IORegistryEntryCreateCFProperty(g, CFSTR("PerformanceStatistics"), NULL, 0));
                const int reports = [d isKindOfClass:NSDictionary.class] && d[@"Device Utilization %"];
                if (toWide(name, 64, nameOf(g).UTF8String)) reportLine(f, L"GPU: %ls%ls", name, reports ? L"" : L" (does not report its usage)");
            }
            IOObjectRelease(all);
        }
        reportLine(f, L"Memory: %.0f GB", memory / 1073741824.0);
        reportLine(f, L"Temperatures: macOS does not offer them to apps");
    }
}
