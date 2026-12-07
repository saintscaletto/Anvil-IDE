#include "anvil/security/secrets.hpp"

#include <dlfcn.h>

#include <cstring>
#include <mutex>

#include "anvil/util/log.hpp"

namespace anvil::secrets {
namespace {

// The public libsecret ABI, declared here instead of including the development
// headers: the build must not depend on libsecret-1-dev being installed in a
// target userland, because the package works without the keyring there.
//
// SecretSchema has kept this layout since 0.18 (2013), and the three
// secret_password_*_sync entry points are variadic with a NULL-terminated list
// of attribute name/value pairs, which is what makes a runtime binding safe.
struct SecretSchemaAttribute {
    const char* name;
    int type;  // SECRET_SCHEMA_ATTRIBUTE_STRING == 0
};

struct SecretSchema {
    int flags;
    const char* name;
    SecretSchemaAttribute attributes[32];
};

struct GErrorLayout {
    unsigned int domain;
    int code;
    char* message;
};

constexpr const char* kCollectionDefault = "default";

SecretSchema g_schema{
    0,
    "dev.anvil.git",
    {
        {"protocol", 0},
        {"server", 0},
        {nullptr, 0},
    },
};

using StoreFn = int (*)(const SecretSchema*, const char*, const char*, const char*, void*,
                        GErrorLayout**, ...);
using LookupFn = char* (*)(const SecretSchema*, void*, GErrorLayout**, ...);
using ClearFn = int (*)(const SecretSchema*, void*, GErrorLayout**, ...);
using ErrorFreeFn = void (*)(GErrorLayout*);

struct Library {
    void* handle = nullptr;
    StoreFn store = nullptr;
    LookupFn lookup = nullptr;
    ClearFn clear = nullptr;
    ErrorFreeFn error_free = nullptr;
    bool ready = false;
};

Library& library() {
    static Library lib = [] {
        Library result;
        // The soname is identical on every supported release; dlopen also
        // accepts the unversioned name when a distribution ships only that.
        const char* names[] = {"libsecret-1.so.0", "libsecret-1.so"};
        for (const char* name : names) {
            result.handle = ::dlopen(name, RTLD_NOW | RTLD_LOCAL);
            if (result.handle != nullptr) break;
        }
        if (result.handle == nullptr) return result;
        result.store = reinterpret_cast<StoreFn>(::dlsym(result.handle, "secret_password_store_sync"));
        result.lookup = reinterpret_cast<LookupFn>(::dlsym(result.handle, "secret_password_lookup_sync"));
        result.clear = reinterpret_cast<ClearFn>(::dlsym(result.handle, "secret_password_clear_sync"));
        result.error_free = reinterpret_cast<ErrorFreeFn>(::dlsym(result.handle, "g_error_free"));
        result.ready = result.store != nullptr && result.lookup != nullptr &&
                       result.clear != nullptr && result.error_free != nullptr;
        return result;
    }();
    return lib;
}

thread_local std::string g_last_error;

void set_last_error(const std::string& message) {
    g_last_error = message;
}

void release_error(GErrorLayout* error) {
    if (error != nullptr && library().error_free != nullptr) {
        library().error_free(error);
    }
}

}  // namespace

const std::string& last_error() { return g_last_error; }

bool available() {
    static const bool ready = library().ready;
    return ready;
}

bool service_reachable() {
    static const bool reachable = [] {
        if (!available()) return false;
        GErrorLayout* error = nullptr;
        char* raw = library().lookup(&g_schema, nullptr, &error, "protocol",
                                     "anvil-probe.invalid", "server", "anvil-probe.invalid",
                                     static_cast<const char*>(nullptr));
        // A probe that finds nothing is a healthy service; only a GError means
        // the service could not be asked at all.
        if (raw != nullptr) {
            std::memset(raw, 0, std::strlen(raw));
            ::free(raw);
        }
        const bool ok = error == nullptr;
        release_error(error);
        return ok;
    }();
    return reachable;
}

std::optional<Credential> lookup(const std::string& protocol, const std::string& host) {
    if (!available() || protocol.empty() || host.empty()) return std::nullopt;
    GErrorLayout* error = nullptr;
    char* raw = library().lookup(&g_schema, nullptr, &error, "protocol", protocol.c_str(),
                                 "server", host.c_str(), static_cast<const char*>(nullptr));
    if (error != nullptr) {
        set_last_error(error->message != nullptr ? error->message : "keyring lookup failed");
    }
    release_error(error);
    if (raw == nullptr) return std::nullopt;
    std::string payload(raw);
    // The payload is "username\npassword"; libsecret owns the buffer and it is
    // freed immediately so the copy is the only remaining instance.
    std::memset(raw, 0, payload.size());
    ::free(raw);
    Credential credential;
    const std::size_t newline = payload.find('\n');
    if (newline == std::string::npos) {
        credential.password = payload;
    } else {
        credential.username = payload.substr(0, newline);
        credential.password = payload.substr(newline + 1);
    }
    wipe(payload);
    return credential;
}

bool store(const std::string& protocol, const std::string& host,
           const Credential& credential) {
    if (!available() || protocol.empty() || host.empty()) return false;
    std::string payload = credential.username + "\n" + credential.password;
    const std::string label = "Anvil IDE: Git credentials for " + host;
    GErrorLayout* error = nullptr;
    const int ok = library().store(&g_schema, kCollectionDefault, label.c_str(),
                                   payload.c_str(), nullptr, &error, "protocol",
                                   protocol.c_str(), "server", host.c_str(),
                                   static_cast<const char*>(nullptr));
    const bool stored = ok != 0 && error == nullptr;
    // The GError text names the D-Bus failure ("collection is locked", "no
    // such object") and never contains the payload, so it is safe to log and
    // is what turns an opaque "keyring refused" into something diagnosable.
    const std::string failure =
        error != nullptr && error->message != nullptr ? error->message : "";
    if (!stored && failure.empty()) set_last_error("the keyring did not confirm the write");
    if (!stored && !failure.empty()) set_last_error(failure);
    release_error(error);
    wipe(payload);
    logging::security_event("secrets.store",
                            Json{{"host", host},
                                 {"protocol", protocol},
                                 {"ok", stored},
                                 {"error", failure}});
    return stored;
}

bool erase(const std::string& protocol, const std::string& host) {
    if (!available() || protocol.empty() || host.empty()) return false;
    GErrorLayout* error = nullptr;
    const int ok = library().clear(&g_schema, nullptr, &error, "protocol", protocol.c_str(),
                                   "server", host.c_str(), static_cast<const char*>(nullptr));
    const bool cleared = ok != 0 && error == nullptr;
    const std::string failure =
        error != nullptr && error->message != nullptr ? error->message : "";
    if (!cleared) set_last_error(failure.empty() ? "the keyring did not confirm" : failure);
    release_error(error);
    logging::security_event("secrets.erase",
                            Json{{"host", host},
                                 {"protocol", protocol},
                                 {"ok", cleared},
                                 {"error", failure}});
    return cleared;
}

void wipe(std::string& value) {
    if (value.empty()) return;
    volatile char* data = value.data();
    for (std::size_t index = 0; index < value.size(); ++index) {
        data[index] = 0;
    }
    value.clear();
}

}  // namespace anvil::secrets
