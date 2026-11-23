#ifndef SYSTEM_MONITOR_HEADER_H
#define SYSTEM_MONITOR_HEADER_H

#include <cstddef>
#include <deque>
#include <string>
#include <vector>


struct SystemInfo {
    std::string osType;
    std::string userName;
    std::string hostName;
    std::string cpuModel;

    int running = 0;
    int sleeping = 0;
    int diskSleep = 0;
    int zombie = 0;
    int stopped = 0;
    int idle = 0;
    int other = 0;
    int totalTasks = 0;
};

struct FanInfo {
    std::string name;
    bool active = false;
    long rpm = 0;
    int level = -1;
    bool hasLevel = false;
};

struct ThermalInfo {
    std::string name;
    double temperature = 0.0;
};

SystemInfo getSystemInfo();
double getCpuUsage();
double getCpuTemperature();
std::vector<FanInfo> getFans();
std::vector<ThermalInfo> getThermals();


struct MemoryInfo {
    double totalKb = 0.0;
    double availableKb = 0.0;
    double usedKb = 0.0;
    double usedPercent = 0.0;

    double swapTotalKb = 0.0;
    double swapUsedKb = 0.0;
    double swapPercent = 0.0;
    bool hasSwap = false;
};

struct DiskInfo {
    std::string path;
    double totalBytes = 0.0;
    double usedBytes = 0.0;
    double freeBytes = 0.0;
    double usedPercent = 0.0;
    bool available = false;
};

struct ProcessInfo {
    int pid = 0;
    std::string name;
    char state = '?';
    std::string stateText;
    double cpuPercent = 0.0;
    double memPercent = 0.0;
    double rssKb = 0.0;
};

MemoryInfo getMemoryInfo();
DiskInfo getDiskInfo(const std::string &path);
std::vector<ProcessInfo> getProcesses();


struct NetInterface {
    std::string name;
    std::string ipv4;

    unsigned long long rxBytes = 0;
    unsigned long long rxPackets = 0;
    unsigned long long rxErrs = 0;
    unsigned long long rxDrop = 0;
    unsigned long long rxFifo = 0;
    unsigned long long rxFrame = 0;
    unsigned long long rxCompressed = 0;
    unsigned long long rxMulticast = 0;

    unsigned long long txBytes = 0;
    unsigned long long txPackets = 0;
    unsigned long long txErrs = 0;
    unsigned long long txDrop = 0;
    unsigned long long txFifo = 0;
    unsigned long long txColls = 0;
    unsigned long long txCarrier = 0;
    unsigned long long txCompressed = 0;
};

std::vector<NetInterface> getNetworkInterfaces();
std::string formatBytes(unsigned long long bytes);


struct GraphState {
    static constexpr std::size_t kMaxSamples = 400;

    std::deque<float> values;
    bool paused = false;
    int fps = 30;
    float yScale = 100.0f;
    float accumulator = 0.0f;
    bool primed = false;
};

void pushGraphSample(GraphState &graph, float value, float deltaTime);

#endif
