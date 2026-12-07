// Git credential helper, invoked by Git itself as
//   anvil-git-credential get|store|erase
// with the credential protocol on stdin. It is the only component that talks
// to the keyring, and it never prints a stored secret except on the `get`
// response Git asked for. Anvil's own process never receives a password.
#include <cstdio>
#include <iostream>
#include <string>
#include <unordered_map>

#include "anvil/security/secrets.hpp"

namespace {

std::unordered_map<std::string, std::string> read_protocol() {
    std::unordered_map<std::string, std::string> fields;
    std::string line;
    while (std::getline(std::cin, line)) {
        if (line.empty()) break;
        const std::size_t equals = line.find('=');
        if (equals == std::string::npos) continue;
        const std::string key = line.substr(0, equals);
        if (key.size() > 64) continue;
        fields[key] = line.substr(equals + 1);
    }
    return fields;
}

}  // namespace

int main(int argc, char** argv) {
    if (argc != 2) return 2;
    const std::string operation = argv[1];
    auto fields = read_protocol();
    const std::string protocol = fields.count("protocol") != 0 ? fields["protocol"] : "";
    const std::string host = fields.count("host") != 0 ? fields["host"] : "";
    if (protocol.empty() || host.empty()) return 1;

    if (operation == "get") {
        const auto stored = anvil::secrets::lookup(protocol, host);
        if (!stored.has_value()) {
            // The reason goes to stderr, which Git forwards to the user; it is
            // the difference between "no credential" and "your keyring is
            // locked", and it never contains the secret itself.
            const std::string& reason = anvil::secrets::last_error();
            if (!reason.empty()) std::cerr << "anvil-git-credential: " << reason << "\n";
            return 1;
        }
        std::cout << "username=" << stored->username << "\n";
        std::cout << "password=" << stored->password << "\n";
        std::cout.flush();
        return 0;
    }
    if (operation == "store") {
        anvil::secrets::Credential credential;
        credential.username = fields.count("username") != 0 ? fields["username"] : "";
        credential.password = fields.count("password") != 0 ? fields["password"] : "";
        if (credential.password.empty()) return 1;
        if (anvil::secrets::store(protocol, host, credential)) return 0;
        const std::string& reason = anvil::secrets::last_error();
        if (!reason.empty()) std::cerr << "anvil-git-credential: " << reason << "\n";
        return 1;
    }
    if (operation == "erase") {
        return anvil::secrets::erase(protocol, host) ? 0 : 1;
    }
    return 2;
}
