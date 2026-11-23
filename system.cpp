#include "header.h"

#include <dirent.h>
#include <pwd.h>
#include <sys/types.h>
#include <unistd.h>

#include <algorithm>
#include <cctype>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <fstream>
#include <sstream>

namespace {

bool readFile(const std::string &path, std::string &out) {
    std::ifstream file(path);
    if (!file.is_open())
        return false;
    std::ostringstream ss;
    ss << file.rdbuf();
    out = ss.str();
    return true;
}

std::string firstLine(const std::string &path) {
    std::ifstream file(path);
    std::string line;
    if (file.is_open() && std::getline(file, line))
        return line;
    return "";
}

std::string readValue(const std::string &path) {
    std::ifstream file(path);
    std::string value;
    if (file.is_open() && (file >> value))
        return value;
    return "";
}

std::string trim(const std::string &s) {
    std::size_t begin = s.find_first_not_of(" \t\r\n");
    if (begin == std::string::npos)
        return "";
    std::size_t end = s.find_last_not_of(" \t\r\n");
    return s.substr(begin, end - begin + 1);
}

std::string unquote(const std::string &s) {
    if (s.size() >= 2 && s.front() == '"' && s.back() == '"')
        return s.substr(1, s.size() - 2);
    return s;
}

std::vector<std::string> listDir(const std::string &path) {
    std::vector<std::string> entries;
    DIR *dir = opendir(path.c_str());
    if (!dir)
        return entries;
    while (struct dirent *entry = readdir(dir)) {
        std::string name = entry->d_name;
        if (name == "." || name == "..")
            continue;
        entries.push_back(name);
    }
    closedir(dir);
    return entries;
}

void countProcessStates(SystemInfo &info) {
    DIR *dir = opendir("/proc");
    if (!dir)
        return;

    while (struct dirent *entry = readdir(dir)) {
        const std::string name = entry->d_name;
        if (name.empty() || !std::all_of(name.begin(), name.end(),
                                          [](unsigned char c) { return std::isdigit(c) != 0; }))
            continue;

        std::ifstream statFile("/proc/" + name + "/stat");
        std::string line;
        if (!statFile.is_open() || !std::getline(statFile, line))
            continue;

        const std::size_t closeParen = line.rfind(')');
        if (closeParen == std::string::npos)
            continue;

        std::size_t pos = closeParen + 1;
        while (pos < line.size() && std::isspace(static_cast<unsigned char>(line[pos])))
            ++pos;
        if (pos >= line.size())
            continue;

        const char state = line[pos];
        switch (state) {
        case 'R': info.running++; break;
        case 'S': info.sleeping++; break;
        case 'D': info.diskSleep++; break;
        case 'Z': info.zombie++; break;
        case 'T':
        case 't': info.stopped++; break;
        case 'I': info.idle++; break;
        default: info.other++; break;
        }
        info.totalTasks++;
    }
    closedir(dir);
}

std::string detectOsType() {
    std::string content;
    if (readFile("/etc/os-release", content)) {
        std::istringstream stream(content);
        std::string line;
        std::string name;
        std::string pretty;
        while (std::getline(stream, line)) {
            if (line.rfind("PRETTY_NAME=", 0) == 0)
                pretty = unquote(trim(line.substr(12)));
            else if (line.rfind("NAME=", 0) == 0 && name.empty())
                name = unquote(trim(line.substr(5)));
        }
        if (!pretty.empty())
            return pretty;
        if (!name.empty())
            return name;
    }

    std::string type = firstLine("/proc/sys/kernel/ostype");
    std::string release = firstLine("/proc/sys/kernel/osrelease");
    if (!type.empty())
        return release.empty() ? type : type + " " + release;
    return "Unknown";
}

std::string detectCpuModel() {
    std::ifstream file("/proc/cpuinfo");
    std::string line;
    std::string fallback;
    if (file.is_open()) {
        while (std::getline(file, line)) {
            const std::size_t sep = line.find(':');
            if (sep == std::string::npos)
                continue;
            std::string key = trim(line.substr(0, sep));
            std::string value = trim(line.substr(sep + 1));
            if (value.empty())
                continue;
            if (key == "model name")
                return value;
            if (key == "Hardware" || key == "Processor" || key == "cpu model") {
                if (fallback.empty())
                    fallback = value;
            }
        }
    }
    return fallback.empty() ? "Unknown" : fallback;
}

double readMilliDegrees(const std::string &path) {
    const std::string raw = readValue(path);
    if (raw.empty())
        return -1.0;
    try {
        double value = std::stod(raw);
        if (value > 1000.0)
            value /= 1000.0;
        return value;
    } catch (...) {
        return -1.0;
    }
}

}

SystemInfo getSystemInfo() {
    SystemInfo info;
    info.osType = detectOsType();

    if (struct passwd *pw = getpwuid(getuid()); pw && pw->pw_name)
        info.userName = pw->pw_name;
    if (info.userName.empty()) {
        if (const char *user = std::getenv("USER"))
            info.userName = user;
    }
    if (info.userName.empty())
        info.userName = "Unknown";

    char host[256] = {0};
    if (gethostname(host, sizeof(host) - 1) == 0)
        info.hostName = host;
    if (info.hostName.empty())
        info.hostName = "Unknown";

    info.cpuModel = detectCpuModel();
    countProcessStates(info);
    return info;
}

double getCpuUsage() {
    static unsigned long long previousTotal = 0;
    static unsigned long long previousIdle = 0;

    std::ifstream file("/proc/stat");
    std::string line;
    if (!file.is_open() || !std::getline(file, line))
        return 0.0;

    std::istringstream stream(line);
    std::string label;
    stream >> label;

    unsigned long long values[8] = {0};
    for (int i = 0; i < 8; ++i)
        stream >> values[i];

    unsigned long long total = 0;
    for (int i = 0; i < 8; ++i)
        total += values[i];
    const unsigned long long idle = values[3] + values[4];

    if (total < previousTotal) {
        previousTotal = total;
        previousIdle = idle;
        return 0.0;
    }

    if (previousTotal == 0) {
        previousTotal = total;
        previousIdle = idle;
        return 0.0;
    }

    const unsigned long long deltaTotal = total - previousTotal;
    const unsigned long long deltaIdle = idle - previousIdle;
    previousTotal = total;
    previousIdle = idle;

    if (deltaTotal == 0)
        return 0.0;

    double usage = 100.0 * static_cast<double>(deltaTotal - deltaIdle) / static_cast<double>(deltaTotal);
    if (usage < 0.0)
        usage = 0.0;
    if (usage > 100.0)
        usage = 100.0;
    return usage;
}

double getCpuTemperature() {
    const std::vector<std::string> hwmons = listDir("/sys/class/hwmon");
    double preferred = -1.0;
    double fallback = -1.0;

    for (const std::string &hwmon : hwmons) {
        const std::string base = "/sys/class/hwmon/" + hwmon;
        const std::string chip = readValue(base + "/name");

        for (const std::string &entry : listDir(base)) {
            if (entry.rfind("temp", 0) != 0 || entry.size() < 11)
                continue;
            if (entry.substr(entry.size() - 6) != "_input")
                continue;

            const std::string index = entry.substr(4, entry.size() - 10);
            const double temp = readMilliDegrees(base + "/" + entry);
            if (temp < 0.0)
                continue;

            const std::string label = readValue(base + "/temp" + index + "_label");
            const std::string combined = chip + " " + label;
            if (combined.find("Package") != std::string::npos ||
                combined.find("Tctl") != std::string::npos ||
                combined.find("Tdie") != std::string::npos ||
                combined.find("cpu") != std::string::npos ||
                combined.find("CPU") != std::string::npos) {
                if (preferred < 0.0)
                    preferred = temp;
            }
            if (fallback < 0.0)
                fallback = temp;
        }
    }

    if (preferred >= 0.0)
        return preferred;
    if (fallback >= 0.0)
        return fallback;

    double zoneFallback = -1.0;
    for (const std::string &zone : listDir("/sys/class/thermal")) {
        if (zone.rfind("thermal_zone", 0) != 0)
            continue;
        const std::string base = "/sys/class/thermal/" + zone;
        const double temp = readMilliDegrees(base + "/temp");
        if (temp < 0.0)
            continue;
        const std::string type = readValue(base + "/type");
        if (type.find("x86_pkg_temp") != std::string::npos ||
            type.find("cpu") != std::string::npos ||
            type.find("CPU") != std::string::npos ||
            type.find("acpitz") != std::string::npos)
            return temp;
        if (zoneFallback < 0.0)
            zoneFallback = temp;
    }
    return zoneFallback < 0.0 ? 0.0 : zoneFallback;
}

std::vector<ThermalInfo> getThermals() {
    std::vector<ThermalInfo> result;
    for (const std::string &zone : listDir("/sys/class/thermal")) {
        if (zone.rfind("thermal_zone", 0) != 0)
            continue;
        const std::string base = "/sys/class/thermal/" + zone;
        const double temp = readMilliDegrees(base + "/temp");
        if (temp < 0.0)
            continue;
        ThermalInfo info;
        info.name = readValue(base + "/type");
        if (info.name.empty())
            info.name = zone;
        info.temperature = temp;
        result.push_back(info);
    }
    return result;
}

std::vector<FanInfo> getFans() {
    std::vector<FanInfo> result;

    for (const std::string &hwmon : listDir("/sys/class/hwmon")) {
        const std::string base = "/sys/class/hwmon/" + hwmon;
        const std::string chip = readValue(base + "/name");

        for (const std::string &entry : listDir(base)) {
            if (entry.rfind("fan", 0) != 0 || entry.size() < 10)
                continue;
            if (entry.substr(entry.size() - 6) != "_input")
                continue;

            const std::string index = entry.substr(3, entry.size() - 9);
            const std::string rawRpm = readValue(base + "/fan" + index + "_input");
            if (rawRpm.empty())
                continue;

            FanInfo fan;
            try {
                fan.rpm = std::stol(rawRpm);
            } catch (...) {
                fan.rpm = 0;
            }

            fan.name = readValue(base + "/fan" + index + "_label");
            if (fan.name.empty())
                fan.name = chip.empty() ? ("fan" + index) : (chip + " fan" + index);

            const std::string pwm = readValue(base + "/pwm" + index + "_input");
            const std::string enable = readValue(base + "/pwm" + index + "_enable");
            if (!pwm.empty()) {
                try {
                    fan.level = std::stoi(pwm);
                    fan.hasLevel = true;
                } catch (...) {
                    fan.hasLevel = false;
                }
            }

            bool enabled = false;
            if (!enable.empty()) {
                try {
                    enabled = std::stoi(enable) > 0;
                } catch (...) {
                    enabled = false;
                }
            }
            fan.active = fan.rpm > 0 || enabled;
            result.push_back(fan);
        }
    }
    return result;
}
