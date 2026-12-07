#pragma once

#include <optional>
#include <string>

namespace anvil::secrets {

// Git credentials live in the freedesktop Secret Service (libsecret) when it is
// installed. libsecret is loaded at runtime with dlopen: the packages must keep
// working on systems where it is absent (Astra userlands, minimal servers), and
// a hard link would turn a nice-to-have into a startup failure there.
//
// The functions never log, echo or serialise a secret. `store` takes the value
// by const reference; callers must overwrite their own buffer afterwards.

// True when libsecret itself was loaded and its entry points resolved.
bool available();

// True when a Secret Service actually answers on D-Bus. A userland can ship
// libsecret-1.so.0 and still have no keyring daemon (Astra, minimal servers,
// containers); the two are different questions and the UI must not confuse
// them. Probed once per process, because a D-Bus round trip is not free.
bool service_reachable();

struct Credential {
    std::string username;
    std::string password;
};

// Keyed by protocol ("https") and host. Returns nullopt when nothing is stored
// or the keyring is unavailable.
std::optional<Credential> lookup(const std::string& protocol, const std::string& host);

// Returns false when the keyring is unavailable or the write failed. A failed
// store is reported to the user; it is never silently downgraded to a file.
bool store(const std::string& protocol, const std::string& host,
           const Credential& credential);

bool erase(const std::string& protocol, const std::string& host);

// Overwrites a string's storage with zeroes. Used on every buffer that held a
// token before it is released.
void wipe(std::string& value);

// The last failure reason from store/erase/lookup on this thread, with the
// GError text when the keyring gave one. Never contains a secret: libsecret
// reports what went wrong with the collection, not what was in it.
[[nodiscard]] const std::string& last_error();

}  // namespace anvil::secrets
