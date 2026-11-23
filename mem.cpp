#include "header.h"

#include <dirent.h>
#include <sys/statvfs.h>
#include <unistd.h>

#include <algorithm>
#include <cctype>
#include <fstream>
#include <map>
#include <sstream>
#include <string>

namespace {

double meminfoValue(const std::map<std::string, double> &values, const char *key) {
    const auto it = values.find(key);
    return it == values.end() ? 0.0 : it->second;
}

std::map<std::string, double> readMeminfo() {
    std::map<std::string, double> values;
    std::ifstream file("/proc/meminfo");
    std::string line;
    while (std::getline(file, line)) {
        const std::size_t colon = line.find(':');
        if (colon == std::string::npos)
            continue;
        const std::string key = line.substr(0, colon);
        std::istringstream stream(line.substr(colon + 1));
        double value = 0.0;
        if (stream >> value)
            values[key] = value;
    }
    return values;
}

unsigned long long readTotalJiffies() {
    std::ifstream file("/proc/stat");
    std::string line;
    if (!file.is_open() || !std::getline(file, line))
        return 0;

    std::istringstream stream(line);
    std::string label;
    stream >> label;

    unsigned long long total = 0;
    for (int i = 0; i < 8; ++i) {
        unsigned long long value = 0;
        stream >> value;
        total += value;
    }
    return total;
}

std::string stateToText(char state) {
    switch (state) {
    case 'R': return "Running";
    case 'S': return "Sleeping";
    case 'D': return "Disk sleep";
    case 'Z': return "Zombie";
    case 'T': return "Stopped";
    case 't': return "Tracing stop";
    case 'I': return "Idle";
    case 'X': return "Dead";
    case 'x': return "Dead";
    case 'W': return "Waking";
    case 'K': return "Wakekill";
    case 'P': return "Parked";
    default: return "Unknown";
    }
}

bool parseProcessStat(const std::string &line, ProcessInfo &process,
                      unsigned long long &cpuTicks) {
    const std::size_t openParen = line.find('(');
    const std::size_t closeParen = line.rfind(')');
    if (openParen == std::string::npos || closeParen == std::string::npos || closeParen <= openParen)
        return false;

    process.name = line.substr(openParen + 1, closeParen - openParen - 1);
    if (process.name.empty())
        process.name = "?";

    std::istringstream stream(line.substr(closeParen + 1));
    std::vector<std::string> fields;
    std::string token;
    while (stream >> token)
        fields.push_back(token);

    if (fields.size() < 22)
        return false;

    process.state = fields[0].empty() ? '?' : fields[0][0];
    process.stateText = stateToText(process.state);

    try {
        const unsigned long long utime = std::stoull(fields[11]);
        const unsigned long long stime = std::stoull(fields[12]);
        cpuTicks = utime + stime;

        const unsigned long long rssPages = std::stoull(fields[21]);
        const long pageSize = sysconf(_SC_PAGESIZE);
        process.rssKb = static_cast<double>(rssPages) * (pageSize > 0 ? pageSize : 4096) / 1024.0;
    } catch (...) {
        return false;
    }
    return true;
}

}

MemoryInfo getMemoryInfo() {
    MemoryInfo info;
    const std::map<std::string, double> values = readMeminfo();

    info.totalKb = meminfoValue(values, "MemTotal");
    info.availableKb = meminfoValue(values, "MemAvailable");
    if (info.availableKb <= 0.0) {
        info.availableKb = meminfoValue(values, "MemFree") +
                           meminfoValue(values, "Buffers") +
                           meminfoValue(values, "Cached") +
                           meminfoValue(values, "SReclaimable") -
                           meminfoValue(values, "Shmem");
        if (info.availableKb < 0.0)
            info.availableKb = 0.0;
    }

    if (info.totalKb > 0.0) {
        info.usedKb = info.totalKb - info.availableKb;
        if (info.usedKb < 0.0)
            info.usedKb = 0.0;
        info.usedPercent = info.usedKb / info.totalKb * 100.0;
    }

    info.swapTotalKb = meminfoValue(values, "SwapTotal");
    const double swapFreeKb = meminfoValue(values, "SwapFree");
    info.hasSwap = info.swapTotalKb > 0.0;
    if (info.hasSwap) {
        info.swapUsedKb = info.swapTotalKb - swapFreeKb;
        if (info.swapUsedKb < 0.0)
            info.swapUsedKb = 0.0;
        info.swapPercent = info.swapUsedKb / info.swapTotalKb * 100.0;
    }
    return info;
}

DiskInfo getDiskInfo(const std::string &path) {
    DiskInfo info;
    info.path = path;

    struct statvfs stat = {};
    if (statvfs(path.c_str(), &stat) != 0)
        return info;

    const double fragment = stat.f_frsize > 0 ? static_cast<double>(stat.f_frsize)
                                              : static_cast<double>(stat.f_bsize);
    info.totalBytes = static_cast<double>(stat.f_blocks) * fragment;
    info.freeBytes = static_cast<double>(stat.f_bfree) * fragment;
    info.usedBytes = info.totalBytes - info.freeBytes;
    if (info.usedBytes < 0.0)
        info.usedBytes = 0.0;
    if (info.totalBytes > 0.0)
        info.usedPercent = info.usedBytes / info.totalBytes * 100.0;
    info.available = true;
    return info;
}

std::vector<ProcessInfo> getProcesses() {
    static std::map<int, unsigned long long> previousTicks;
    static unsigned long long previousTotal = 0;

    std::vector<ProcessInfo> processes;
    std::map<int, unsigned long long> currentTicks;

    const MemoryInfo memory = getMemoryInfo();
    const unsigned long long totalJiffies = readTotalJiffies();
    const unsigned long long deltaTotal = totalJiffies > previousTotal ? totalJiffies - previousTotal : 0;

    long coreCount = sysconf(_SC_NPROCESSORS_ONLN);
    if (coreCount < 1)
        coreCount = 1;

    DIR *dir = opendir("/proc");
    if (!dir)
        return processes;

    while (struct dirent *entry = readdir(dir)) {
        const std::string name = entry->d_name;
        if (name.empty() || !std::all_of(name.begin(), name.end(),
                                          [](unsigned char c) { return std::isdigit(c) != 0; }))
            continue;

        int pid = 0;
        try {
            pid = std::stoi(name);
        } catch (...) {
            continue;
        }

        std::ifstream statFile("/proc/" + name + "/stat");
        std::string line;
        if (!statFile.is_open() || !std::getline(statFile, line))
            continue;

        ProcessInfo process;
        process.pid = pid;
        unsigned long long ticks = 0;
        if (!parseProcessStat(line, process, ticks))
            continue;

        currentTicks[pid] = ticks;

        const auto previous = previousTicks.find(pid);
        if (previous != previousTicks.end() && deltaTotal > 0) {
            const unsigned long long deltaProcess = ticks >= previous->second ? ticks - previous->second : 0;
            process.cpuPercent = 100.0 * static_cast<double>(deltaProcess) /
                                 static_cast<double>(deltaTotal) * static_cast<double>(coreCount);
            if (process.cpuPercent < 0.0)
                process.cpuPercent = 0.0;
        }

        if (memory.totalKb > 0.0)
            process.memPercent = process.rssKb / memory.totalKb * 100.0;

        processes.push_back(process);
    }
    closedir(dir);

    previousTicks.swap(currentTicks);
    previousTotal = totalJiffies;

    std::sort(processes.begin(), processes.end(), [](const ProcessInfo &a, const ProcessInfo &b) {
        if (a.cpuPercent != b.cpuPercent)
            return a.cpuPercent > b.cpuPercent;
        return a.pid < b.pid;
    });

    return processes;
}
