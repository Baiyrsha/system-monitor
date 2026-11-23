#include "header.h"

#include <arpa/inet.h>
#include <ifaddrs.h>
#include <netinet/in.h>
#include <sys/socket.h>

#include <cctype>
#include <cstdio>
#include <fstream>
#include <map>
#include <sstream>

namespace {

std::string trim(const std::string &s) {
    const std::size_t begin = s.find_first_not_of(" \t\r\n");
    if (begin == std::string::npos)
        return "";
    const std::size_t end = s.find_last_not_of(" \t\r\n");
    return s.substr(begin, end - begin + 1);
}

std::map<std::string, std::string> readIpv4Addresses() {
    std::map<std::string, std::string> addresses;

    struct ifaddrs *interfaces = nullptr;
    if (getifaddrs(&interfaces) != 0)
        return addresses;

    for (struct ifaddrs *ifa = interfaces; ifa != nullptr; ifa = ifa->ifa_next) {
        if (!ifa->ifa_addr || ifa->ifa_addr->sa_family != AF_INET)
            continue;

        char buffer[INET_ADDRSTRLEN] = {0};
        const auto *address = reinterpret_cast<struct sockaddr_in *>(ifa->ifa_addr);
        if (!inet_ntop(AF_INET, &address->sin_addr, buffer, sizeof(buffer)))
            continue;

        const std::string name = ifa->ifa_name ? ifa->ifa_name : "";
        if (name.empty())
            continue;

        if (addresses.find(name) == addresses.end())
            addresses[name] = buffer;
    }

    freeifaddrs(interfaces);
    return addresses;
}

}

std::vector<NetInterface> getNetworkInterfaces() {
    std::vector<NetInterface> result;

    const std::map<std::string, std::string> addresses = readIpv4Addresses();

    std::ifstream file("/proc/net/dev");
    std::string line;
    int lineNumber = 0;
    while (std::getline(file, line)) {
        if (lineNumber < 2) {
            ++lineNumber;
            continue;
        }
        ++lineNumber;

        const std::size_t colon = line.find(':');
        if (colon == std::string::npos)
            continue;

        NetInterface net;
        net.name = trim(line.substr(0, colon));
        if (net.name.empty())
            continue;

        const auto address = addresses.find(net.name);
        net.ipv4 = address == addresses.end() ? "" : address->second;

        std::istringstream stream(line.substr(colon + 1));
        unsigned long long values[16] = {0};
        for (int i = 0; i < 16; ++i) {
            if (!(stream >> values[i]))
                values[i] = 0;
        }

        net.rxBytes = values[0];
        net.rxPackets = values[1];
        net.rxErrs = values[2];
        net.rxDrop = values[3];
        net.rxFifo = values[4];
        net.rxFrame = values[5];
        net.rxCompressed = values[6];
        net.rxMulticast = values[7];

        net.txBytes = values[8];
        net.txPackets = values[9];
        net.txErrs = values[10];
        net.txDrop = values[11];
        net.txFifo = values[12];
        net.txColls = values[13];
        net.txCarrier = values[14];
        net.txCompressed = values[15];

        result.push_back(net);
    }
    return result;
}

std::string formatBytes(unsigned long long bytes) {
    static const char *units[] = {"B", "KB", "MB", "GB", "TB", "PB"};
    const int lastUnit = static_cast<int>(sizeof(units) / sizeof(units[0])) - 1;

    if (bytes < 1024ULL)
        return std::to_string(bytes) + " B";

    double value = static_cast<double>(bytes);
    int unit = 0;
    while (value >= 1024.0 && unit < lastUnit) {
        value /= 1024.0;
        ++unit;
    }

    char buffer[64] = {0};
    std::snprintf(buffer, sizeof(buffer), "%.2f %s", value, units[unit]);
    return buffer;
}
