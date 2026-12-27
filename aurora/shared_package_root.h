#pragma once

#include <fstream>
#include <sstream>
#include <string>
#include <unistd.h>

namespace SharedPackageRoot {

inline bool validPackageId(const std::string &id)
{
    const std::string prefix = "ru.androidcompatibilitylayer.";
    if (id.size() <= prefix.size() || id.size() > 255 || id.compare(0, prefix.size(), prefix) != 0)
        return false;
    for (char c : id)
        if (!((c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') ||
              (c >= '0' && c <= '9') || c == '.' || c == '-' || c == '_'))
            return false;
    return true;
}

inline std::string forPackage(const std::string &id, const std::string &appRoot,
                              const std::string &commonRoot, std::string *error,
                              std::istream *mountInfo = nullptr, std::string *certificateId = nullptr)
{
    if (error) error->clear();
    if (certificateId) certificateId->clear();
    const auto fail = [error](const char *message) -> std::string {
        if (error) *error = message;
        return {};
    };
    if (!validPackageId(id)) return fail("Invalid running package identity");
    std::ifstream input(appRoot + "/" + id + "/current/aurora.pkg", std::ios::binary);
    if (!input) return fail("Installed package metadata is unavailable");
    char bytes[8193];
    input.read(bytes, sizeof(bytes));
    const std::streamsize count = input.gcount();
    if (input.bad() || count == sizeof(bytes))
        return fail("Installed package metadata cannot be read or is too large");

    std::string section, packageId, organization, application, certificate;
    std::istringstream lines(std::string(bytes, static_cast<size_t>(count)));
    std::string line;
    while (std::getline(lines, line)) {
        if (!line.empty() && line.back() == '\r') line.pop_back();
        if (line.size() >= 2 && line.front() == '[' && line.back() == ']') {
            section = line.substr(1, line.size() - 2);
            continue;
        }
        const auto equals = line.find('=');
        if (equals == std::string::npos) continue;
        const std::string key = line.substr(0, equals);
        std::string *value = nullptr;
        if (section == "general" && key == "id") value = &packageId;
        else if (section == "general" && key == "orgname") value = &organization;
        else if (section == "general" && key == "appname") value = &application;
        else if (section == "certificate" && key == "id") value = &certificate;
        if (value) {
            if (!value->empty()) return fail("Duplicate installed package metadata");
            *value = line.substr(equals + 1);
            if (value->empty()) return fail("Invalid installed package metadata");
        }
    }
    if (packageId != id || organization != "ru.androidcompatibilitylayer" ||
            organization + "." + application != id)
        return fail("Installed package identity does not match the running executable");
    if (certificate.size() != 64) return fail("Invalid installed package certificate ID");
    for (char c : certificate)
        if (!((c >= '0' && c <= '9') || (c >= 'a' && c <= 'f')))
            return fail("Invalid installed package certificate ID");
    const std::string certificateRoot = commonRoot + "/" + certificate;
    bool projected = false;
    if (mountInfo) {
        std::string mountLine;
        while (std::getline(*mountInfo, mountLine)) {
            std::istringstream fields(mountLine);
            std::string mountId, parentId, device, root, mountPoint;
            if (fields >> mountId >> parentId >> device >> root >> mountPoint) {
                if (mountPoint == commonRoot)
                    projected = root == certificateRoot;
            }
        }
    }
    if (certificateId) *certificateId = certificate;
    return (projected ? commonRoot : certificateRoot) + "/appmanager";
}

inline std::string current(std::string *error, std::string *certificateId = nullptr)
{
    if (certificateId) certificateId->clear();
    char executable[4096];
    const ssize_t length = readlink("/proc/self/exe", executable, sizeof(executable));
    if (length <= 0 || static_cast<size_t>(length) == sizeof(executable)) {
        if (error) *error = "Running executable identity is unavailable";
        return {};
    }
    const std::string path(executable, static_cast<size_t>(length));
    const size_t slash = path.find_last_of('/');
    const std::string id = slash == std::string::npos ? path : path.substr(slash + 1);
    std::ifstream mountInfo("/proc/self/mountinfo");
    return forPackage(id, "/opt/app", "/usr/share/common/ru.androidcompatibilitylayer",
                      error, mountInfo ? &mountInfo : nullptr, certificateId);
}

}
