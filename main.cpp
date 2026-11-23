#include "header.h"

#include "imgui.h"
#include "imgui_impl_opengl3.h"
#include "imgui_impl_sdl.h"

#include <SDL.h>
#include <GL/gl.h>

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <iterator>
#include <set>
#include <string>
#include <vector>

namespace {

constexpr double kNetworkUsageMaxBytes = 2.0 * 1024.0 * 1024.0 * 1024.0;

struct AppData {
    SystemInfo system;
    MemoryInfo memory;
    DiskInfo disk;
    std::vector<ProcessInfo> processes;
    std::vector<NetInterface> network;
    std::vector<FanInfo> fans;
    std::vector<ThermalInfo> thermals;

    double cpuUsage = 0.0;
    double cpuTemperature = 0.0;
    long fanRpm = 0;

    GraphState cpuGraph;
    GraphState fanGraph;
    GraphState thermalGraph;

    double cpuTimer = 0.0;
    double systemTimer = 0.0;
    double memoryTimer = 0.0;
    double diskTimer = 0.0;
    double processTimer = 0.0;
    double networkTimer = 0.0;
    double hardwareTimer = 0.0;

    ImGuiTextFilter processFilter;
    std::set<int> selectedPids;
};

std::string humanFromBytes(double bytes) {
    if (bytes <= 0.0)
        return "0 B";
    return formatBytes(static_cast<unsigned long long>(bytes));
}

void refreshHardware(AppData &data) {
    data.cpuTemperature = getCpuTemperature();
    data.fans = getFans();
    data.thermals = getThermals();
    data.fanRpm = data.fans.empty() ? 0 : data.fans.front().rpm;
}

void primeData(AppData &data) {
    data.system = getSystemInfo();
    data.memory = getMemoryInfo();
    data.disk = getDiskInfo("/");
    data.processes = getProcesses();
    data.network = getNetworkInterfaces();
    refreshHardware(data);
    data.cpuUsage = getCpuUsage();
}

void updateData(AppData &data, float deltaTime) {
    data.cpuTimer += deltaTime;
    if (data.cpuTimer >= 0.10) {
        data.cpuUsage = getCpuUsage();
        data.cpuTimer = 0.0;
    }

    data.systemTimer += deltaTime;
    if (data.systemTimer >= 1.5) {
        data.system = getSystemInfo();
        data.systemTimer = 0.0;
    }

    data.memoryTimer += deltaTime;
    if (data.memoryTimer >= 1.0) {
        data.memory = getMemoryInfo();
        data.memoryTimer = 0.0;
    }

    data.diskTimer += deltaTime;
    if (data.diskTimer >= 3.0) {
        data.disk = getDiskInfo("/");
        data.diskTimer = 0.0;
    }

    data.processTimer += deltaTime;
    if (data.processTimer >= 0.75) {
        data.processes = getProcesses();
        data.processTimer = 0.0;
    }

    data.networkTimer += deltaTime;
    if (data.networkTimer >= 1.0) {
        data.network = getNetworkInterfaces();
        data.networkTimer = 0.0;
    }

    data.hardwareTimer += deltaTime;
    if (data.hardwareTimer >= 1.0) {
        refreshHardware(data);
        data.hardwareTimer = 0.0;
    }

    pushGraphSample(data.cpuGraph, static_cast<float>(data.cpuUsage), deltaTime);
    pushGraphSample(data.fanGraph, static_cast<float>(data.fanRpm), deltaTime);
    pushGraphSample(data.thermalGraph, static_cast<float>(data.cpuTemperature), deltaTime);
}

void drawGraphControls(GraphState &graph, const char *id, float minY, float maxY) {
    ImGui::PushID(id);
    ImGui::Checkbox("Pause", &graph.paused);
    ImGui::SameLine();
    ImGui::SetNextItemWidth(150.0f);
    ImGui::SliderInt("Graph FPS", &graph.fps, 1, 60);
    ImGui::SameLine();
    ImGui::SetNextItemWidth(190.0f);
    ImGui::SliderFloat("Y scale", &graph.yScale, minY, maxY, "%.0f");
    ImGui::PopID();
}

void drawPlot(const char *id, GraphState &graph, float height, const ImVec4 &color, const char *overlay) {
    std::vector<float> values(graph.values.begin(), graph.values.end());
    if (values.empty())
        values.push_back(0.0f);

    ImGui::PushStyleColor(ImGuiCol_PlotLines, color);
    ImGui::PlotLines(id, values.data(), static_cast<int>(values.size()), 0, overlay, 0.0f,
                     graph.yScale, ImVec2(-1.0f, height));
    ImGui::PopStyleColor();
}

void drawTaskTable(const SystemInfo &system) {
    if (!ImGui::BeginTable("##taskcounts", 8,
                           ImGuiTableFlags_Borders | ImGuiTableFlags_RowBg | ImGuiTableFlags_SizingStretchSame))
        return;

    const char *headers[8] = {"Running", "Sleeping", "Uninterruptible", "Zombie",
                              "Stopped/Traced", "Idle", "Other", "Total"};
    for (int i = 0; i < 8; ++i)
        ImGui::TableSetupColumn(headers[i]);
    ImGui::TableHeadersRow();

    const int values[8] = {system.running, system.sleeping, system.diskSleep, system.zombie,
                           system.stopped, system.idle, system.other, system.totalTasks};

    ImGui::TableNextRow();
    for (int i = 0; i < 8; ++i) {
        ImGui::TableSetColumnIndex(i);
        ImGui::Text("%d", values[i]);
    }
    ImGui::EndTable();
}

void drawSystemTab(AppData &data) {
    ImGui::Text("Operating system : %s", data.system.osType.c_str());
    ImGui::Text("User             : %s", data.system.userName.c_str());
    ImGui::Text("Hostname         : %s", data.system.hostName.c_str());
    ImGui::Text("CPU              : %s", data.system.cpuModel.c_str());

    ImGui::Spacing();
    ImGui::SeparatorText("Tasks / processes");
    drawTaskTable(data.system);

    ImGui::Spacing();
    ImGui::SeparatorText("Resources");
    if (ImGui::BeginTabBar("ResourceTabs")) {
        if (ImGui::BeginTabItem("CPU")) {
            char overlay[64];
            std::snprintf(overlay, sizeof(overlay), "CPU usage: %.1f %%", data.cpuUsage);
            drawGraphControls(data.cpuGraph, "cpu", 10.0f, 200.0f);
            drawPlot("##cpu_plot", data.cpuGraph, 320.0f, ImVec4(0.26f, 0.78f, 0.45f, 1.0f), overlay);
            ImGui::EndTabItem();
        }
        if (ImGui::BeginTabItem("Fan")) {
            if (data.fans.empty()) {
                ImGui::TextUnformatted("No fan sensor found on this machine.");
            } else {
                for (const FanInfo &fan : data.fans) {
                    ImGui::BulletText("%s", fan.name.c_str());
                    ImGui::Text("    Status : %s", fan.active ? "active / enabled" : "inactive");
                    ImGui::Text("    Speed  : %ld RPM", fan.rpm);
                    if (fan.hasLevel)
                        ImGui::Text("    Level  : %d (%.0f %%)", fan.level,
                                    static_cast<double>(fan.level) / 255.0 * 100.0);
                    else
                        ImGui::TextUnformatted("    Level  : n/a");
                }
            }
            ImGui::Spacing();
            char overlay[64];
            std::snprintf(overlay, sizeof(overlay), "Fan: %ld RPM", data.fanRpm);
            drawGraphControls(data.fanGraph, "fan", 100.0f, 6000.0f);
            drawPlot("##fan_plot", data.fanGraph, 320.0f, ImVec4(0.30f, 0.62f, 0.95f, 1.0f), overlay);
            ImGui::EndTabItem();
        }
        if (ImGui::BeginTabItem("Thermal")) {
            ImGui::Text("CPU temperature: %.1f C", data.cpuTemperature);
            for (const ThermalInfo &thermal : data.thermals)
                ImGui::BulletText("%s : %.1f C", thermal.name.c_str(), thermal.temperature);
            ImGui::Spacing();
            char overlay[64];
            std::snprintf(overlay, sizeof(overlay), "Temperature: %.1f C", data.cpuTemperature);
            drawGraphControls(data.thermalGraph, "thermal", 20.0f, 120.0f);
            drawPlot("##thermal_plot", data.thermalGraph, 320.0f, ImVec4(0.95f, 0.55f, 0.25f, 1.0f), overlay);
            ImGui::EndTabItem();
        }
        ImGui::EndTabBar();
    }
}

void drawProgress(const char *label, double used, double total, double percent) {
    if (total <= 0.0) {
        ImGui::Text("%s: not available", label);
        return;
    }
    char overlay[192];
    std::snprintf(overlay, sizeof(overlay), "%s  %.1f %%  (%s / %s)", label, percent,
                  humanFromBytes(used).c_str(), humanFromBytes(total).c_str());
    ImGui::ProgressBar(static_cast<float>(used / total), ImVec2(-1.0f, 26.0f), overlay);
}

void drawProcessTable(AppData &data) {
    data.processFilter.Draw("Filter (PID / name / state)", 300.0f);
    ImGui::SameLine();
    if (ImGui::Button("Clear selection"))
        data.selectedPids.clear();
    ImGui::SameLine();
    ImGui::Text("Selected: %d / %d", static_cast<int>(data.selectedPids.size()),
                static_cast<int>(data.processes.size()));

    float tableHeight = ImGui::GetContentRegionAvail().y;
    if (tableHeight < 150.0f)
        tableHeight = 150.0f;

    const ImGuiTableFlags flags = ImGuiTableFlags_Borders | ImGuiTableFlags_RowBg |
                                  ImGuiTableFlags_ScrollY | ImGuiTableFlags_Resizable |
                                  ImGuiTableFlags_SizingStretchProp;
    if (!ImGui::BeginTable("##processes", 5, flags, ImVec2(0.0f, tableHeight)))
        return;

    ImGui::TableSetupScrollFreeze(0, 1);
    ImGui::TableSetupColumn("PID", ImGuiTableColumnFlags_WidthFixed, 90.0f);
    ImGui::TableSetupColumn("Name", ImGuiTableColumnFlags_WidthStretch);
    ImGui::TableSetupColumn("State", ImGuiTableColumnFlags_WidthFixed, 140.0f);
    ImGui::TableSetupColumn("CPU %", ImGuiTableColumnFlags_WidthFixed, 100.0f);
    ImGui::TableSetupColumn("Memory %", ImGuiTableColumnFlags_WidthFixed, 110.0f);
    ImGui::TableHeadersRow();

    for (const ProcessInfo &process : data.processes) {
        if (data.processFilter.IsActive()) {
            const std::string pidText = std::to_string(process.pid);
            if (!data.processFilter.PassFilter(process.name.c_str()) &&
                !data.processFilter.PassFilter(pidText.c_str()) &&
                !data.processFilter.PassFilter(process.stateText.c_str()))
                continue;
        }

        ImGui::TableNextRow();
        ImGui::TableSetColumnIndex(0);
        ImGui::PushID(process.pid);

        const bool selected = data.selectedPids.count(process.pid) > 0;
        char pidText[32];
        std::snprintf(pidText, sizeof(pidText), "%d", process.pid);
        if (ImGui::Selectable(pidText, selected,
                              ImGuiSelectableFlags_SpanAllColumns | ImGuiSelectableFlags_AllowOverlap)) {
            if (selected)
                data.selectedPids.erase(process.pid);
            else
                data.selectedPids.insert(process.pid);
        }

        ImGui::TableSetColumnIndex(1);
        ImGui::TextUnformatted(process.name.c_str());
        ImGui::TableSetColumnIndex(2);
        ImGui::TextUnformatted(process.stateText.c_str());
        ImGui::TableSetColumnIndex(3);
        ImGui::Text("%.1f", process.cpuPercent);
        ImGui::TableSetColumnIndex(4);
        ImGui::Text("%.1f", process.memPercent);

        ImGui::PopID();
    }

    ImGui::EndTable();
}

void drawMemoryTab(AppData &data) {
    ImGui::SeparatorText("Physical memory (RAM)");
    drawProgress("RAM", data.memory.usedKb * 1024.0, data.memory.totalKb * 1024.0, data.memory.usedPercent);

    ImGui::Spacing();
    ImGui::SeparatorText("Virtual memory (SWAP)");
    if (data.memory.hasSwap)
        drawProgress("SWAP", data.memory.swapUsedKb * 1024.0, data.memory.swapTotalKb * 1024.0,
                     data.memory.swapPercent);
    else
        ImGui::TextUnformatted("SWAP is not configured on this machine.");

    ImGui::Spacing();
    ImGui::SeparatorText("Disk usage (/)");
    if (data.disk.available)
        drawProgress("Disk", data.disk.usedBytes, data.disk.totalBytes, data.disk.usedPercent);
    else
        ImGui::TextUnformatted("Disk information is not available.");

    ImGui::Spacing();
    ImGui::SeparatorText("Processes");
    drawProcessTable(data);
}

void drawNetStatsTable(const AppData &data, bool rx, float height) {
    const ImGuiTableFlags flags = ImGuiTableFlags_Borders | ImGuiTableFlags_RowBg |
                                  ImGuiTableFlags_ScrollY | ImGuiTableFlags_Resizable |
                                  ImGuiTableFlags_SizingStretchProp;
    if (!ImGui::BeginTable(rx ? "##rx_table" : "##tx_table", 9, flags, ImVec2(0.0f, height)))
        return;

    const char *headersRx[9] = {"Interface", "bytes", "packets", "errs", "drop",
                                "fifo", "frame", "compressed", "multicast"};
    const char *headersTx[9] = {"Interface", "bytes", "packets", "errs", "drop",
                                "fifo", "colls", "carrier", "compressed"};
    const char **headers = rx ? headersRx : headersTx;
    for (int i = 0; i < 9; ++i)
        ImGui::TableSetupColumn(headers[i]);

    ImGui::TableSetupScrollFreeze(0, 1);
    ImGui::TableHeadersRow();

    for (const NetInterface &net : data.network) {
        ImGui::TableNextRow();
        ImGui::TableSetColumnIndex(0);
        ImGui::TextUnformatted(net.name.c_str());

        unsigned long long values[8];
        if (rx) {
            const unsigned long long rxValues[8] = {net.rxBytes, net.rxPackets, net.rxErrs, net.rxDrop,
                                                    net.rxFifo, net.rxFrame, net.rxCompressed, net.rxMulticast};
            std::copy(std::begin(rxValues), std::end(rxValues), std::begin(values));
        } else {
            const unsigned long long txValues[8] = {net.txBytes, net.txPackets, net.txErrs, net.txDrop,
                                                    net.txFifo, net.txColls, net.txCarrier, net.txCompressed};
            std::copy(std::begin(txValues), std::end(txValues), std::begin(values));
        }

        for (int i = 0; i < 8; ++i) {
            ImGui::TableSetColumnIndex(i + 1);
            if (i == 0)
                ImGui::Text("%llu (%s)", values[i], formatBytes(values[i]).c_str());
            else
                ImGui::Text("%llu", values[i]);
        }
    }

    ImGui::EndTable();
}

void drawNetUsage(const AppData &data, bool rx, const ImVec4 &color) {
    if (data.network.empty()) {
        ImGui::TextUnformatted("No network interfaces found.");
        return;
    }

    ImGui::PushStyleColor(ImGuiCol_PlotHistogram, color);
    for (const NetInterface &net : data.network) {
        const unsigned long long bytes = rx ? net.rxBytes : net.txBytes;
        double fraction = static_cast<double>(bytes) / kNetworkUsageMaxBytes;
        if (fraction < 0.0)
            fraction = 0.0;
        if (fraction > 1.0)
            fraction = 1.0;

        ImGui::TextUnformatted(net.name.c_str());
        ImGui::SameLine();
        ImGui::TextDisabled("%s", rx ? "RX" : "TX");

        char overlay[192];
        std::snprintf(overlay, sizeof(overlay), "%s / 2.00 GB", formatBytes(bytes).c_str());
        ImGui::ProgressBar(static_cast<float>(fraction), ImVec2(-1.0f, 24.0f), overlay);
    }
    ImGui::PopStyleColor();
}

void drawNetworkTab(AppData &data) {
    ImGui::SeparatorText("IPv4 addresses");
    if (data.network.empty())
        ImGui::TextUnformatted("No network interfaces found.");
    for (const NetInterface &net : data.network) {
        ImGui::BulletText("%s : %s", net.name.c_str(),
                          net.ipv4.empty() ? "no IPv4 address" : net.ipv4.c_str());
    }

    ImGui::Spacing();
    ImGui::SeparatorText("Statistics");
    if (ImGui::BeginTabBar("NetStatsTabs")) {
        const float tableHeight = ImGui::GetTextLineHeightWithSpacing() * 10.0f;
        if (ImGui::BeginTabItem("RX")) {
            drawNetStatsTable(data, true, tableHeight);
            ImGui::EndTabItem();
        }
        if (ImGui::BeginTabItem("TX")) {
            drawNetStatsTable(data, false, tableHeight);
            ImGui::EndTabItem();
        }
        ImGui::EndTabBar();
    }

    ImGui::Spacing();
    ImGui::SeparatorText("Usage (0 - 2 GB)");
    if (ImGui::BeginTabBar("NetUsageTabs")) {
        if (ImGui::BeginTabItem("RX usage")) {
            drawNetUsage(data, true, ImVec4(0.26f, 0.78f, 0.45f, 1.0f));
            ImGui::EndTabItem();
        }
        if (ImGui::BeginTabItem("TX usage")) {
            drawNetUsage(data, false, ImVec4(0.95f, 0.62f, 0.25f, 1.0f));
            ImGui::EndTabItem();
        }
        ImGui::EndTabBar();
    }
}

void applyStyle() {
    ImGui::StyleColorsDark();
    ImGuiStyle &style = ImGui::GetStyle();
    style.WindowRounding = 6.0f;
    style.FrameRounding = 4.0f;
    style.GrabRounding = 4.0f;
    style.ScrollbarRounding = 4.0f;
    style.TabRounding = 4.0f;
    style.WindowPadding = ImVec2(12.0f, 12.0f);
    style.ItemSpacing = ImVec2(8.0f, 7.0f);

    ImVec4 *colors = style.Colors;
    colors[ImGuiCol_WindowBg] = ImVec4(0.07f, 0.08f, 0.10f, 1.00f);
    colors[ImGuiCol_TitleBg] = ImVec4(0.09f, 0.10f, 0.13f, 1.00f);
    colors[ImGuiCol_TitleBgActive] = ImVec4(0.11f, 0.13f, 0.17f, 1.00f);
    colors[ImGuiCol_Tab] = ImVec4(0.11f, 0.13f, 0.17f, 1.00f);
    colors[ImGuiCol_TabHovered] = ImVec4(0.22f, 0.34f, 0.52f, 1.00f);
    colors[ImGuiCol_TabActive] = ImVec4(0.18f, 0.28f, 0.44f, 1.00f);
    colors[ImGuiCol_Header] = ImVec4(0.18f, 0.28f, 0.44f, 0.55f);
    colors[ImGuiCol_HeaderHovered] = ImVec4(0.22f, 0.34f, 0.52f, 0.80f);
    colors[ImGuiCol_HeaderActive] = ImVec4(0.24f, 0.38f, 0.58f, 1.00f);
}

void drawMainWindow(AppData &data) {
    const ImGuiIO &io = ImGui::GetIO();
    ImGui::SetNextWindowPos(ImVec2(0.0f, 0.0f));
    ImGui::SetNextWindowSize(io.DisplaySize);
    const ImGuiWindowFlags flags = ImGuiWindowFlags_NoTitleBar | ImGuiWindowFlags_NoResize |
                                   ImGuiWindowFlags_NoMove | ImGuiWindowFlags_NoCollapse |
                                   ImGuiWindowFlags_NoBringToFrontOnFocus;

    ImGui::Begin("Desktop System Monitor", nullptr, flags);
    ImGui::TextUnformatted("Desktop System Monitor");
    ImGui::SameLine();
    ImGui::TextDisabled("|  %s@%s", data.system.userName.c_str(), data.system.hostName.c_str());
    ImGui::Separator();

    if (ImGui::BeginTabBar("MainTabs")) {
        if (ImGui::BeginTabItem("System")) {
            drawSystemTab(data);
            ImGui::EndTabItem();
        }
        if (ImGui::BeginTabItem("Memory & Process")) {
            drawMemoryTab(data);
            ImGui::EndTabItem();
        }
        if (ImGui::BeginTabItem("Network")) {
            drawNetworkTab(data);
            ImGui::EndTabItem();
        }
        ImGui::EndTabBar();
    }

    ImGui::End();
}

}

void pushGraphSample(GraphState &graph, float value, float deltaTime) {
    if (graph.paused) {
        graph.accumulator = 0.0f;
        return;
    }
    if (!graph.primed) {
        graph.values.push_back(value);
        graph.primed = true;
        return;
    }

    if (graph.fps < 1)
        graph.fps = 1;

    const float interval = 1.0f / static_cast<float>(graph.fps);
    graph.accumulator += deltaTime;

    int guard = 0;
    while (graph.accumulator >= interval && guard < 600) {
        graph.values.push_back(value);
        graph.accumulator -= interval;
        ++guard;
    }

    while (graph.values.size() > GraphState::kMaxSamples)
        graph.values.pop_front();
}

int main(int, char **) {
    if (SDL_Init(SDL_INIT_VIDEO | SDL_INIT_TIMER) != 0) {
        std::fprintf(stderr, "Error: SDL_Init failed: %s\n", SDL_GetError());
        return 1;
    }

    SDL_GL_SetAttribute(SDL_GL_CONTEXT_MAJOR_VERSION, 3);
    SDL_GL_SetAttribute(SDL_GL_CONTEXT_MINOR_VERSION, 0);
    SDL_GL_SetAttribute(SDL_GL_DOUBLEBUFFER, 1);
    SDL_GL_SetAttribute(SDL_GL_DEPTH_SIZE, 24);
    SDL_GL_SetAttribute(SDL_GL_STENCIL_SIZE, 8);

    SDL_Window *window = SDL_CreateWindow(
        "Desktop System Monitor",
        SDL_WINDOWPOS_CENTERED, SDL_WINDOWPOS_CENTERED,
        1200, 800,
        SDL_WINDOW_OPENGL | SDL_WINDOW_RESIZABLE | SDL_WINDOW_ALLOW_HIGHDPI);
    if (!window) {
        std::fprintf(stderr, "Error: SDL_CreateWindow failed: %s\n", SDL_GetError());
        SDL_Quit();
        return 1;
    }

    SDL_GLContext glContext = SDL_GL_CreateContext(window);
    if (!glContext) {
        std::fprintf(stderr, "Error: SDL_GL_CreateContext failed: %s\n", SDL_GetError());
        SDL_DestroyWindow(window);
        SDL_Quit();
        return 1;
    }
    SDL_GL_MakeCurrent(window, glContext);
    SDL_GL_SetSwapInterval(1);

    IMGUI_CHECKVERSION();
    ImGui::CreateContext();
    ImGuiIO &io = ImGui::GetIO();
    io.ConfigFlags |= ImGuiConfigFlags_NavEnableKeyboard;
    io.IniFilename = nullptr;

    applyStyle();

    ImGui_ImplSDL_InitForOpenGL(window, glContext);
    ImGui_ImplOpenGL3_Init("#version 130");

    AppData data;
    primeData(data);

    bool running = true;
    while (running) {
        SDL_Event event;
        while (SDL_PollEvent(&event)) {
            ImGui_ImplSDL_ProcessEvent(&event);
            if (event.type == SDL_QUIT)
                running = false;
            else if (event.type == SDL_WINDOWEVENT &&
                     event.window.event == SDL_WINDOWEVENT_CLOSE &&
                     event.window.windowID == SDL_GetWindowID(window))
                running = false;
        }

        ImGui_ImplOpenGL3_NewFrame();
        ImGui_ImplSDL_NewFrame();
        ImGui::NewFrame();

        float deltaTime = io.DeltaTime;
        if (!(deltaTime > 0.0f))
            deltaTime = 1.0f / 60.0f;

        updateData(data, deltaTime);
        drawMainWindow(data);

        ImGui::Render();

        int width = 0;
        int height = 0;
        SDL_GL_GetDrawableSize(window, &width, &height);
        glViewport(0, 0, width, height);
        glClearColor(0.05f, 0.06f, 0.08f, 1.0f);
        glClear(GL_COLOR_BUFFER_BIT);
        ImGui_ImplOpenGL3_RenderDrawData(ImGui::GetDrawData());
        SDL_GL_SwapWindow(window);
    }

    ImGui_ImplOpenGL3_Shutdown();
    ImGui_ImplSDL_Shutdown();
    ImGui::DestroyContext();

    SDL_GL_DeleteContext(glContext);
    SDL_DestroyWindow(window);
    SDL_Quit();
    return 0;
}
