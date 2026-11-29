#include "resource_usage.h"
#include <algorithm>
#include <chrono>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <map>
#include <sstream>
#include <string>
#include <thread>
#include <unistd.h>
namespace {

struct ProcessCpuSample {
    std::uint64_t process_ticks;
    juan::CpuTimes system_times;
};

juan::ResourceResult<ProcessCpuSample> get_process_cpu_sample(pid_t pid) {
    auto process_ticks = juan::get_process_cpu_ticks(pid);
    if (!process_ticks) {
        return std::unexpected(process_ticks.error());
    }

    auto system_times = juan::get_cpu_times();
    if (!system_times) {
        return std::unexpected(system_times.error());
    }

    return ProcessCpuSample{*process_ticks, *system_times};
}

} // namespace

// CPU/RAM Usage View Functions
std::string juan::view() {

    std::ostringstream respuesta;

    auto memory_usage = get_memory_usage();

    if (memory_usage) {

        respuesta << "Memory Usage: " << memory_usage->used_percent << "%\n";

    } else {

        respuesta << "Memory Usage: unavailable (" << memory_usage.error().message() << ")\n";
    }

    auto previous_cpu_times = get_cpu_times();

    if (!previous_cpu_times) {

        respuesta << "CPU Usage: unavailable (" << previous_cpu_times.error().message() << ")\n";

        return respuesta.str();
    }

    std::this_thread::sleep_for(std::chrono::milliseconds(100));

    auto current_cpu_times = get_cpu_times();

    if (!current_cpu_times) {

        respuesta << "CPU Usage: unavailable (" << current_cpu_times.error().message() << ")\n";

    } else if (auto cpu_usage = system_cpu_percent(*previous_cpu_times, *current_cpu_times)) {

        respuesta << "CPU Usage: " << cpu_usage->percent << "%\n";

    } else {

        respuesta << "CPU Usage: unavailable " << "(could not calculate sample)\n";
    }

    return respuesta.str();
}

[[nodiscard]] juan::ResourceResult<juan::MemoryUsage> juan::get_memory_usage() {
    // Implementación de la función para leer el uso de memoria
    std::ifstream meminfo("/proc/meminfo");
    if (!meminfo.is_open()) {
        return std::unexpected(std::make_error_code(std::errc::io_error));
    }

    std::uint64_t total_kb = 0;
    std::uint64_t available_kb = 0;
    bool has_total = false;
    bool has_available = false;

    std::string line;
    while (std::getline(meminfo, line)) {
        std::istringstream ss(line);
        std::string key;
        std::uint64_t value = 0;
        if (!(ss >> key >> value)) {
            continue;
        }
        if (key == "MemTotal:") {
            total_kb = value;
            has_total = true;
        } else if (key == "MemAvailable:") {
            available_kb = value;
            has_available = true;
        }
        if (has_total && has_available) {
            break;
        }
    }

    if (!has_total || !has_available || total_kb == 0) {
        return std::unexpected(std::make_error_code(std::errc::bad_message));
    }

    const std::uint64_t total_bytes = total_kb * 1024;
    const std::uint64_t available_bytes = available_kb * 1024;
    const std::uint64_t used_bytes = total_bytes - available_bytes;

    return MemoryUsage{total_bytes, available_bytes, used_bytes,
                       100.0 * static_cast<double>(used_bytes) / static_cast<double>(total_bytes)};
}

[[nodiscard]] juan::ResourceResult<juan::CpuTimes> juan::get_cpu_times() {
    // Implementación de la función para leer los tiempos de CPU
    std::ifstream cpustat("/proc/stat");
    if (!cpustat.is_open()) {
        return std::unexpected(std::make_error_code(std::errc::io_error));
    }

    // Primera línea: cpu user nice system idle iowait irq softirq steal guest guest_nice
    std::string label;
    cpustat >> label;
    if (label != "cpu") {
        return std::unexpected(std::make_error_code(std::errc::bad_message));
    }

    std::uint64_t v[8] = {0};
    for (auto& field : v) {
        if (!(cpustat >> field)) {
            return std::unexpected(std::make_error_code(std::errc::bad_message));
        }
    }

    // guest y guest_nice ya están incluidos en user y nice, por eso no se suman
    const std::uint64_t idle = v[3] + v[4]; // idle + iowait
    const std::uint64_t total = v[0] + v[1] + v[2] + v[3] + v[4] + v[5] + v[6] + v[7];

    return CpuTimes{total, idle};
}

[[nodiscard]] std::optional<juan::CpuUsage>
juan::system_cpu_percent(const juan::CpuTimes& previous, const juan::CpuTimes& current) noexcept {
    // Implementación de la función para calcular el uso de CPU basado en los tiempos anteriores y
    // actuales
    if (current.total_ticks <= previous.total_ticks || current.idle_ticks < previous.idle_ticks) {
        return std::nullopt; // No se puede calcular el uso si los ticks actuales son menores o
                             // iguales a los anteriores
    }

    const std::uint64_t total_diff = current.total_ticks - previous.total_ticks;
    const std::uint64_t idle_diff = current.idle_ticks - previous.idle_ticks;

    const double usage_percent =
        100.0 * (1.0 - static_cast<double>(idle_diff) / static_cast<double>(total_diff));

    return CpuUsage{usage_percent};
}

// Lee utime + stime acumulados del proceso (en ticks) desde /proc/PID/stat
[[nodiscard]] juan::ResourceResult<std::uint64_t> juan::get_process_cpu_ticks(pid_t pid) {
    std::ifstream stat("/proc/" + std::to_string(pid) + "/stat");
    if (!stat.is_open()) {
        return std::unexpected(std::make_error_code(std::errc::no_such_process));
    }

    std::string line;
    if (!std::getline(stat, line)) {
        return std::unexpected(std::make_error_code(std::errc::io_error));
    }

    const auto close_paren = line.rfind(')');
    if (close_paren == std::string::npos || close_paren + 2 >= line.size()) {
        return std::unexpected(std::make_error_code(std::errc::bad_message));
    }

    std::istringstream ss(line.substr(close_paren + 2));

    std::string skip;
    for (int field = 3; field <= 13; ++field) {
        if (!(ss >> skip)) {
            return std::unexpected(std::make_error_code(std::errc::bad_message));
        }
    }

    std::uint64_t utime = 0;
    std::uint64_t stime = 0;
    if (!(ss >> utime >> stime)) {
        return std::unexpected(std::make_error_code(std::errc::bad_message));
    }

    return utime + stime;
}

juan::ProcessUsage juan::get_process_usage(pid_t pid) {
    auto memory_percent = [&]() -> ResourceResult<double> {
        auto process_memory = get_process_memory(pid);
        if (!process_memory) {
            return std::unexpected(process_memory.error());
        }

        auto total_memory = get_memory_usage();
        if (!total_memory) {
            return std::unexpected(total_memory.error());
        }

        return 100.0 * static_cast<double>(process_memory->rss_bytes) /
               static_cast<double>(total_memory->total_bytes);
    }();

    auto cpu_percent = [&]() -> ResourceResult<double> {
        auto previous_sample = get_process_cpu_sample(pid);
        if (!previous_sample) {
            return std::unexpected(previous_sample.error());
        }

        std::this_thread::sleep_for(std::chrono::milliseconds(100));

        auto current_sample = get_process_cpu_sample(pid);
        if (!current_sample) {
            return std::unexpected(current_sample.error());
        }

        const long cpu_count = sysconf(_SC_NPROCESSORS_ONLN);
        if (cpu_count <= 0) {
            return std::unexpected(std::make_error_code(std::errc::not_supported));
        }

        auto cpu_usage =
            process_cpu_percent(previous_sample->process_ticks, current_sample->process_ticks,
                                previous_sample->system_times, current_sample->system_times,
                                static_cast<unsigned>(cpu_count));
        if (!cpu_usage) {
            return std::unexpected(std::make_error_code(std::errc::bad_message));
        }

        return cpu_usage->percent;
    }();

    return ProcessUsage{memory_percent, cpu_percent};
}

std::string juan::print_process_usage(const ProcessUsage& usage) {

    std::ostringstream respuesta;

    if (usage.memory_usage_percent) {

        respuesta << "Memory Usage: " << *usage.memory_usage_percent << "%\n";

    } else {

        respuesta << "Memory Usage: unavailable (" << usage.memory_usage_percent.error().message()
                  << ")\n";
    }

    if (usage.cpu_usage_percent) {

        respuesta << "CPU Usage: " << *usage.cpu_usage_percent << "%\n";

    } else {

        respuesta << "CPU Usage: unavailable (" << usage.cpu_usage_percent.error().message()
                  << ")\n";
    }

    return respuesta.str();
}

std::string juan::view_pid(pid_t pid) {

    return print_process_usage(get_process_usage(pid));
}

// Lee la memoria residente (RSS) y virtual del proceso desde /proc/PID/status
[[nodiscard]] juan::ResourceResult<juan::ProcessMemoryUsage> juan::get_process_memory(pid_t pid) {
    std::ifstream status("/proc/" + std::to_string(pid) + "/status");
    if (!status.is_open()) {
        return std::unexpected(std::make_error_code(std::errc::no_such_process));
    }

    std::uint64_t rss_kb = 0;
    std::uint64_t virtual_kb = 0;
    bool has_rss = false;

    std::string line;
    while (std::getline(status, line)) {
        std::istringstream ss(line);
        std::string key;
        std::uint64_t value = 0;
        if (!(ss >> key >> value)) {
            continue;
        }
        if (key == "VmRSS:") {
            rss_kb = value;
            has_rss = true;
        } else if (key == "VmSize:") {
            virtual_kb = value;
        }
    }

    if (!has_rss) {
        return std::unexpected(std::make_error_code(std::errc::bad_message));
    }

    return ProcessMemoryUsage{rss_kb * 1024, virtual_kb * 1024};
}

// Calcula el % de CPU del proceso entre dos lecturas (100% = un core completo)
[[nodiscard]] std::optional<juan::CpuUsage>
juan::process_cpu_percent(std::uint64_t previous_process_ticks, std::uint64_t current_process_ticks,
                          const juan::CpuTimes& previous_system,
                          const juan::CpuTimes& current_system, unsigned cpu_count) noexcept {
    if (cpu_count == 0 || current_system.total_ticks <= previous_system.total_ticks ||
        current_process_ticks < previous_process_ticks) {
        return std::nullopt;
    }

    const std::uint64_t process_diff = current_process_ticks - previous_process_ticks;
    const std::uint64_t total_diff = current_system.total_ticks - previous_system.total_ticks;

    const double usage_percent =
        100.0 * static_cast<double>(process_diff) / static_cast<double>(total_diff) * cpu_count;

    return CpuUsage{usage_percent};
}
namespace {

struct GroupProcess {

    uint64_t cpuTicks;
    uint64_t startTime;
    uint64_t rssBytes;
};

using GroupSnapshot = std::map<pid_t, GroupProcess>;

GroupSnapshot read_group(pid_t pgid) {

    GroupSnapshot processes;

    std::error_code ec;

    long pageSize = sysconf(_SC_PAGESIZE);

    if (pageSize <= 0) {
        return processes;
    }

    for (const auto& entry : std::filesystem::directory_iterator("/proc", ec)) {

        std::string name = entry.path().filename().string();

        if (name.empty() || name.find_first_not_of("0123456789") != std::string::npos) {

            continue;
        }

        std::ifstream file(entry.path() / "stat");

        std::string line;

        if (!std::getline(file, line)) {
            continue;
        }

        auto endName = line.rfind(')');

        if (endName == std::string::npos) {
            continue;
        }

        std::istringstream data(line.substr(endName + 1));

        std::string fields[22];

        bool valid = true;

        for (auto& field : fields) {

            if (!(data >> field)) {
                valid = false;
                break;
            }
        }

        if (!valid) {
            continue;
        }

        try {

            pid_t processGroup = std::stol(fields[2]);

            if (processGroup != pgid) {
                continue;
            }

            // Ignorar procesos zombis.
            if (fields[0] == "Z") {
                continue;
            }

            uint64_t userTicks = std::stoull(fields[11]);

            uint64_t systemTicks = std::stoull(fields[12]);

            uint64_t startTime = std::stoull(fields[19]);

            long long rssPages = std::stoll(fields[21]);

            pid_t pid = std::stol(name);

            processes[pid] = {

                userTicks + systemTicks,

                startTime,

                static_cast<uint64_t>(std::max(0LL, rssPages)) * static_cast<uint64_t>(pageSize)};

        } catch (const std::exception&) {

            continue;
        }
    }

    return processes;
}

} // namespace
std::string juan::view_group(pid_t pgid) {

    std::ostringstream respuesta;

    long ticksPerSecond = sysconf(_SC_CLK_TCK);

    if (pgid <= 0 || ticksPerSecond <= 0) {

        return "Recursos no disponibles.\n";
    }

    // Primera medicion.
    auto inicio = std::chrono::steady_clock::now();

    auto previous = read_group(pgid);

    std::this_thread::sleep_for(std::chrono::milliseconds(100));

    // Segunda medicion.
    auto current = read_group(pgid);

    auto fin = std::chrono::steady_clock::now();

    double elapsed = std::chrono::duration<double>(fin - inicio).count();

    uint64_t totalTicks = 0;

    uint64_t totalMemory = 0;

    for (const auto& [pid, process] : current) {

        totalMemory += process.rssBytes;

        auto it = previous.find(pid);

        if (it == previous.end()) {
            continue;
        }

        // Comprobar que sigue siendo el mismo proceso.
        if (it->second.startTime != process.startTime) {
            continue;
        }

        if (process.cpuTicks >= it->second.cpuTicks) {

            totalTicks += process.cpuTicks - it->second.cpuTicks;
        }
    }

    double cpuPercent = 0.0;

    if (elapsed > 0.0) {

        cpuPercent = (static_cast<double>(totalTicks) / static_cast<double>(ticksPerSecond)) /
                     elapsed * 100.0;
    }

    auto memory = get_memory_usage();

    respuesta << "Procesos del grupo: " << current.size() << "\n";

    if (memory && memory->total_bytes > 0) {

        double memoryPercent =
            static_cast<double>(totalMemory) / static_cast<double>(memory->total_bytes) * 100.0;

        respuesta << "Memory Usage: " << memoryPercent << "%\n";

    } else {

        respuesta << "Memory Usage: No disponible\n";
    }

    respuesta << "CPU Usage: " << cpuPercent << "%\n";

    return respuesta.str();
}