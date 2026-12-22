// Network services that stay offline: NIM's /dev/nim and /dev/boss, and NET's /dev/ac_main and
// /dev/ndm. Sockets and TLS reach the host's network (ios_socket.cpp, ios_nssl.cpp), and AC reports the
// connection to it.
//
// These nn::ipc devices take one IOS_Ioctlv 0 whose output group holds the request
// {1, interface, 0, method, parameters} followed by the vectors of input data, and whose input group
// holds the reply {nn::Result, value} followed by the vectors of output data (read from nn_act.rpl,
// journal 2026-12-03). Every method succeeds and returns zeros: no tasks, no downloads. BOSS also keeps
// the news storage the Menu registers, and AC answers whether a connection is up.
#include "ios.h"
#include "net.h"
#include "runtime.h"
#include <cstring>
#include <set>

namespace {

constexpr uint32_t kSuccess = 0;
constexpr uint32_t kParameters = 0x10;

class Offline : public ios::Device {
    const char *name;
    std::set<uint64_t> reported;

protected:
    // Answers a method the service keeps state for, into the reply and output vectors, which are zero.
    virtual bool answer(uint32_t, uint32_t, const ios::Ioctlv &) { return false; }

public:
    explicit Offline(const char *name) : name(name) {}
    int32_t ioctlv(int32_t, const ios::Ioctlv &request) override {
        if (request.cmd != 0 || request.in.empty() || request.out.empty() || request.in[0].len < 4 ||
            request.out[0].len < kParameters)
            return ios::kInvalidArgument;
        uint32_t header = request.out[0].addr, interface = ld32(header + 4), method = ld32(header + 0xC);
        for (const ios::Buffer &buffer : request.in) memset(host(buffer.addr), 0, buffer.len);
        st32(request.in[0].addr, kSuccess);
        if (answer(interface, method, request)) return ios::kOk;
        if (reported.insert((uint64_t)interface << 32 | method).second) {
            if (request.out[0].len >= 0x20)
                log_line("%s: interface %u method 0x%x params %08x %08x %08x %08x reply %u", name, interface,
                         method, ld32(header + 0x10), ld32(header + 0x14), ld32(header + 0x18),
                         ld32(header + 0x1C), request.in.empty() ? 0 : request.in[0].len);
            else
                log_line("%s: interface %u method 0x%x reply %u", name, interface, method,
                         request.in.empty() ? 0 : request.in[0].len);
        }
        return ios::kOk;
    }
};

// BOSS's news storage: the title and directory of the BOSS storage that holds the notifications. The
// Menu registers its own when BOSS answers that none is registered (men 0x020c86e0), and the HOME Menu
// opens it to show them (hbm 0x020a09c0), halting if it cannot. BOSS keeps it in newsStorage.info
// (0xe20b450c); here it lasts while the host runs, and the Menu registers it again at its next start.
constexpr uint32_t kNewsInterface = 1, kRegisterNewsStorage = 0x133, kGetNewsStorage = 0x134, kGetDataList = 0x187;
// GetNewsStorageInfo's result when nothing is registered (0xe20b454c), and where its reply holds the
// storage (nn_boss 0x0200e4c8).
constexpr uint32_t kNewsStorageNotRegistered = 0xA021FA80, kNewsReply = 4;
// Storage::GetDataList names a storage by title ID and directory 4 bytes into the parameters (nn_boss
// 0x02014e40). Its reply holds the count and whether the storage exists (0x02014ce8), and the call
// fails when it does not. The news storage exists and holds nothing, as nothing was downloaded.
constexpr uint32_t kDataListStorage = kParameters + 4, kDataListExists = 8;
// The title ID and directory name, which name a storage.
constexpr uint32_t kStorageName = 0x10;

class Boss : public Offline {
    // The title ID, directory name and size, 8 bytes each, as RegisterNewsStorageInfo sends them
    // (nn_boss 0x0200e2f4) and GetNewsStorageInfo returns them.
    uint8_t news[kStorageName + 8] = {};
    bool news_registered = false;

protected:
    bool answer(uint32_t interface, uint32_t method, const ios::Ioctlv &request) override {
        if (interface != kNewsInterface) return false;
        const ios::Buffer &params = request.out[0], &reply = request.in[0];
        if (method == kGetDataList) {
            bool news_storage = news_registered && params.len >= kDataListStorage + kStorageName &&
                                reply.len > kDataListExists &&
                                memcmp(host(params.addr + kDataListStorage), news, kStorageName) == 0;
            if (news_storage) st8(reply.addr + kDataListExists, 1);
            return news_storage;
        }
        if (method == kRegisterNewsStorage && params.len >= kParameters + sizeof news) {
            memcpy(news, host(params.addr + kParameters), sizeof news);
            news_registered = true;
            return true;
        }
        if (method != kGetNewsStorage || reply.len < kNewsReply + sizeof news) return false;
        if (news_registered)
            memcpy(host(reply.addr + kNewsReply), news, sizeof news);
        else
            st32(reply.addr, kNewsStorageNotRegistered);
        return true;
    }

public:
    Boss() : Offline("boss") {}
};

// AC's IsApplicationConnected (nn_ac 0x02004750): the reply holds whether the caller's connection is up
// at 4, then the access point and NIC types (0x020046ac). IOSU's processes ask it before they go online.
constexpr uint32_t kAcInterface = 0, kIsApplicationConnected = 0x607, kConnectedReply = 4;

class Ac : public Offline {
protected:
    bool answer(uint32_t interface, uint32_t method, const ios::Ioctlv &request) override {
        if (interface != kAcInterface || method != kIsApplicationConnected || request.in[0].len <= kConnectedReply)
            return false;
        st8(request.in[0].addr + kConnectedReply, net::connected());
        return true;
    }

public:
    Ac() : Offline("ac") {}
};

// Minimal nn_act stub. The console's account is slot 1, from the NAND's account.dat
// (usr/save/system/act/80000001: AccountId "Lyticx", MiiName "jacob", persistent id 0x80000001).
// GetAccountInfo (method 2) answers for that slot only; the other slots report AccountNotFound as
// on the console, which is how the Menu counts the accounts.
class Act : public Offline {
    uint64_t requests = 0;

    static constexpr uint32_t kSlot = 1, kPersistentId = 0x80000001, kPrincipalId = 0x6B24F0EC;
    static constexpr uint32_t kSystemSlot = 0xFF;
    static constexpr uint64_t kTransferableIdBase = 0x8000044422ABD7ull;
    static constexpr uint32_t kAccountNotFound = 0xA071F480; // nn::act::ResultAccountNotFound

    // The account's Mii (InfoType 7): the MiiData item of account.dat verbatim, an FFLStoreData
    // (0x60 bytes) including its author fields and CRC-16 at 0x5E. Recomputing the CRC over a
    // zeroed author block makes FFL reject it as a corrupt user Mii.
    static constexpr uint8_t kMii[] = {
        0x03, 0x00, 0x00, 0x40, 0xC8, 0xE7, 0x9B, 0xC5, 0x40, 0x84, 0xE0, 0xF0,
        0xD3, 0x2B, 0x49, 0xAA, 0x34, 0xAF, 0x2C, 0x58, 0xE6, 0x53, 0x00, 0x00,
        0x00, 0x40, 0x6A, 0x00, 0x61, 0x00, 0x63, 0x00, 0x6F, 0x00, 0x62, 0x00,
        0x00, 0x00, 0x45, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x40, 0x40,
        0x00, 0x00, 0x21, 0x01, 0x02, 0x68, 0x44, 0x18, 0x26, 0x34, 0x46, 0x14,
        0x81, 0x12, 0x17, 0x68, 0x0D, 0x00, 0x00, 0x29, 0x00, 0x52, 0x48, 0x50,
        0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
        0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0xBA, 0xD1,
    };
    static constexpr uint8_t kMiiName[22] = {0x00, 0x6A, 0x00, 0x61, 0x00, 0x63, 0x00, 0x6F, 0x00, 0x62, 0x00};

    // Copies an output field into the reply's data vectors (in[1..]), which are the caller's
    // buffers, in order.
    static void put(const ios::Ioctlv &request, const void *data, size_t size) {
        const uint8_t *bytes = static_cast<const uint8_t *>(data);
        for (size_t i = 1; i < request.in.size() && size; i++) {
            size_t n = std::min<size_t>(request.in[i].len, size);
            if (n) memcpy(host(request.in[i].addr), bytes, n);
            bytes += n;
            size -= n;
        }
    }
    template <typename T> static void put_value(const ios::Ioctlv &request, T value) {
        uint8_t bytes[sizeof(T)];
        for (size_t i = 0; i < sizeof(T); i++) bytes[i] = (uint8_t)(value >> (8 * (sizeof(T) - 1 - i)));
        put(request, bytes, sizeof bytes);
    }

    static uint32_t swap_bytes(uint32_t x) { return (x << 8) & 0xFF0000 | (x << 24) | (x >> 8) & 0xFF00 | (x >> 24); }
    // Nintendo's Mii scrambling, from decaf's ios_fpd_act_accountdata.cpp (sub_E30BD3A0).
    static uint64_t scramble(uint32_t a, uint32_t b) {
        uint32_t v2 = swap_bytes(b), v3 = swap_bytes(a);
        uint32_t v4 = v2 ^ (v2 ^ (v2 >> 7)) & 0xAA00AA ^ (((v2 ^ (v2 >> 7)) & 0xAA00AA) << 7);
        uint32_t v5 = v3 ^ (v3 ^ (v3 >> 7)) & 0xAA00AA ^ (((v3 ^ (v3 >> 7)) & 0xAA00AA) << 7);
        uint32_t v6 = v5 ^ (v5 ^ (v5 >> 14)) & 0xCCCC ^ (((v5 ^ (v5 >> 14)) & 0xCCCC) << 14);
        uint32_t v7 = v4 ^ (v4 ^ (v4 >> 14)) & 0xCCCC ^ (((v4 ^ (v4 >> 14)) & 0xCCCC) << 14);
        uint32_t lo = v7 & 0xF0F0F0F0 | (v6 >> 4) & 0xF0F0F0F;
        uint32_t hi = 16 * v7 & 0xF0F0F0F0 | v6 & 0xF0F0F0F;
        lo = (uint32_t)(lo << 8) & 0xFF0000 | lo << 24 | (lo >> 8) & 0xFF00 | lo >> 24;
        hi = (uint32_t)(hi << 8) & 0xFF0000 | hi << 24 | (hi >> 8) & 0xFF00 | hi >> 24;
        return lo | (uint64_t)hi << 32;
    }
    // The author ID of a Mii, from a transferable ID base (decaf calculateTransferableId).
    static uint64_t transferable_id(uint64_t base, uint16_t index) {
        uint32_t high = (uint32_t)(base >> 32), low = (uint32_t)base;
        uint32_t v3 = ((uint32_t)index << 6) | high;
        uint32_t v4 = ((v3 >> 16) & 0x1C0) | ((low << 3) & 0x38) | ((v3 >> 6) & 7);
        return scramble(v3 ^ (((v4 << 31) | (v4 << 22) | (v4 >> 5) | (v4 >> 23) | (v4 >> 14) | (v4 << 4) | (v4 << 13)) & 0xFFFFFE3F),
                        low ^ ((v4 << 27) | (v4 << 9) | (v4 << 18) | v4));
    }

    // The account's data for an InfoType (nn_act_enum.h), written to the caller's buffer.
    static void account_info(const ios::Ioctlv &request, uint32_t type) {
        switch (type) {
        case 5: put_value(request, kPersistentId); break;   // PersistentId
        case 7: put(request, kMii, sizeof kMii); break;     // Mii
        case 8: put(request, "Lyticx", 17); break;          // AccountId, zero padded
        case 10: put_value(request, (uint16_t)1994); put_value(request, (uint8_t)10); put_value(request, (uint8_t)18); break;
        case 11: put_value(request, (uint32_t)110); break;  // Country
        case 12: put_value(request, kPrincipalId); break;   // PrincipalId
        case 14: put_value(request, (uint8_t)1); break;     // IsPasswordCacheEnabled
        case 19: put_value(request, (uint8_t)1); break;     // Gender
        case 22: put_value(request, (uint8_t)1); break;     // ParentalControlSlot
        case 23: put_value(request, (uint32_t)0x6E0F0000); break; // SimpleAddressId
        case 26: put_value(request, (uint8_t)1); break;     // IsCommitted
        case 27: put(request, kMiiName, sizeof kMiiName); break;
        case 28: put(request, "kDAXI3YJo4QXRxTs", 17); break; // NfsPassword
        case 29: put_value(request, (uint8_t)1); break;     // HasEciVirtualAccount
        case 30: put(request, "Europe/London", 14); break;  // TimeZoneId
        case 32: put_value(request, (uint8_t)1); break;     // IsMailAddressValidated
        case 39: put_value(request, kPrincipalId); break;   // StickyPrincipalId
        default: break; // zeros, as the fields not known here
        }
    }

protected:
    bool answer(uint32_t interface, uint32_t method, const ios::Ioctlv &request) override {
        if (interface == 0) {
            const uint32_t params = request.out[0].addr, reply = request.in[0].addr;
            if (method == 0x2) { // GetAccountInfo(slot, buffer, info type)
                uint32_t slot = ld8(params + 0x10), type = ld32(params + 0x1C);
                if (slot != kSlot) { st32(reply, kAccountNotFound); return true; }
                account_info(request, type);
                return true;
            }
            if (method == 0x1) { // GetCommonInfo(buffer, info type)
                // The info type is at +0x18 here; +0x1C holds stale bytes from an earlier
                // GetAccountInfo in the shared request buffer.
                uint32_t type = ld32(params + 0x18);
                if (type == 1) put_value(request, (uint8_t)1);      // NumOfAccounts
                else if (type == 2 || type == 3) put_value(request, (uint8_t)kSlot); // SlotNo, DefaultAccount
                else if (type == 5) put_value(request, kPersistentId);
                else if (type == 27) put(request, kMiiName, sizeof kMiiName);
                return true;
            }
            if (method == 0x4) { // GetTransferableId(slot, index)
                uint32_t slot = ld8(params + 0x10), index = ld32(params + 0x14);
                if (slot != kSlot && slot != kSystemSlot) { st32(reply, kAccountNotFound); return true; }
                uint64_t id = transferable_id(kTransferableIdBase, (uint16_t)index);
                for (int i = 0; i < 8; i++) st8(reply + 4 + i, (uint8_t)(id >> (56 - 8 * i)));
                return true;
            }
            if (method == 0x14) { st32(reply + 4, kPersistentId); return true; }
        }
        // interface 3 (admin/info) method 2 observed with 64-byte reply: return slot 1.
        if (interface == 3) {
            if (request.in[0].len >= 8) st32(request.in[0].addr + 4, 1);
            if (request.in.size() > 1 && request.in[1].len >= 4) st32(request.in[1].addr, 1);
            return true;
        }
        return false;
    }
public:
    Act() : Offline("act") {}
    int32_t ioctlv(int32_t fd, const ios::Ioctlv &request) override {
        const uint64_t n = requests++;
        uint32_t iface = 0, method = 0;
        if (!request.out.empty() && request.out[0].len >= 0x10) { iface = ld32(request.out[0].addr + 4); method = ld32(request.out[0].addr + 0xC); }
        int32_t rc = Offline::ioctlv(fd, request);
        if (n < 60) {
            fprintf(stderr, "[act] ioctlv#%llu in=%zu out=%zu iface=0x%x method=0x%x",
                    (unsigned long long)n, request.in.size(), request.out.size(), iface, method);
            if (iface == 0 && !request.out.empty() && request.out[0].len >= 0x20) {
                uint32_t slot = ld8(request.out[0].addr + 0x10), type = ld32(request.out[0].addr + (method == 0x1 ? 0x18 : 0x1C));
                if (method == 0x2) fprintf(stderr, " slot=%u type=%u", slot, type);
                else fprintf(stderr, " a=%08x type=%u", slot, type);
            }
            fprintf(stderr, "\n");
        }
        return rc;
    }
};

const ios::Registration g_nim("/dev/nim", std::make_unique<Offline>("nim"));
const ios::Registration g_boss("/dev/boss", std::make_unique<Boss>());
const ios::Registration g_ac("/dev/ac_main", std::make_unique<Ac>());
const ios::Registration g_act("/dev/act", std::make_unique<Act>());
const ios::Registration g_pdm("/dev/pdm", std::make_unique<Offline>("pdm"));
const ios::Registration g_ndm("/dev/ndm", std::make_unique<Offline>("ndm"));

// The user configuration (/dev/usr_cfg): root opens it before it can start anything. The
// requests are the ones coreinit's UC driver sends; see runtime/ucdb.h for the items.
class UsrCfg : public ios::Device {
    std::set<uint32_t> reported;

public:
    int32_t ioctl(int32_t, const ios::Ioctl &request) override {
        if (reported.insert(request.cmd).second)
            log_line("usr_cfg: ioctl 0x%x (in %u, out %u)", request.cmd, request.in.len, request.out.len);
        if (request.out.addr && request.out.len) memset(host(request.out.addr), 0, request.out.len);
        return ios::kOk;
    }
    int32_t ioctlv(int32_t, const ios::Ioctlv &request) override {
        if (reported.insert(request.cmd | 0x10000u).second)
            log_line("usr_cfg: ioctlv 0x%x (in %zu, out %zu)", request.cmd, request.in.size(), request.out.size());
        for (const ios::Buffer &buffer : request.out)
            if (buffer.addr && buffer.len) memset(host(buffer.addr), 0, buffer.len);
        return ios::kOk;
    }
};
const ios::Registration g_usr_cfg("/dev/usr_cfg", std::make_unique<UsrCfg>());

} // namespace
