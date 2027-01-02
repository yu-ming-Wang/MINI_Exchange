#include "latency_monitor.hpp"
#include <algorithm>
#include <numeric>
#include <iostream>

void LatencyMonitor::record(long ns) {
    std::lock_guard<std::mutex> lock(mtx);
    samples.push_back(ns);
}

void LatencyMonitor::record_symbol(const std::string& symbol, long ns) {
    std::lock_guard<std::mutex> lock(mtx);
    symbol_samples[symbol].push_back(ns);
}

void LatencyMonitor::export_csv(const std::string& filename) const {

    // 1) 先把資料快照出來，縮短持鎖時間，避免自我死鎖
    std::vector<long> data_copy;
    {
        std::lock_guard<std::mutex> lock(mtx);
        data_copy = samples;
    }


    // 🔹 Debug 輸出樣本數
    std::cerr << "[LatencyMonitor] Exporting " << data_copy.size() << " samples\n";


    {
        std::ofstream file(filename);
        if (!file.is_open()) {
            std::cerr << "[LatencyMonitor] Cannot open file: " << filename << "\n";
            return;
        }

        if (data_copy.empty()) {
            file << "No data recorded.\n";
            return;
        }

        // 2) use no lock version
        file << "Total Orders," << data_copy.size() << "\n";
        file << "Average (ns)," << calculate_average(data_copy) << "\n";
        file << "Median (ns),"  << calculate_median(data_copy)  << "\n";
        file << "P90 (ns),"     << calculate_percentile(data_copy, 90) << "\n";
        file << "P99 (ns),"     << calculate_percentile(data_copy, 99) << "\n";

        file << "Latency (ns)\n";
        for (long ns : data_copy) file << ns << "\n";
    }

    // === 新增：_human.csv（μs 為主，附 ns / ms 三欄） ===
    // 推導輸出檔名：<原名去掉.csv>_human.csv
    std::string human_name = filename;
    if (human_name.size() >= 4 && human_name.substr(human_name.size()-4) == ".csv") {
        human_name.erase(human_name.size()-4);
    }
    human_name += "_human.csv";

    std::ofstream human(human_name);
    if (!human.is_open()) {
        std::cerr << "[LatencyMonitor] Cannot open file: " << human_name << "\n";
        return;
    }

    if (data_copy.empty()) {
        human << "No data recorded.\n";
        return;
    }

    // 統計值用 μs 輸出，更易讀
    auto to_us = [&](double ns) { return ns / 1000.0; };
    human << "Total Samples," << data_copy.size() << "\n";
    human << "Average (us),"  << to_us(calculate_average(data_copy)) << "\n";
    human << "Median (us),"   << to_us(calculate_median(data_copy))  << "\n";
    human << "P90 (us),"      << to_us(calculate_percentile(data_copy, 90)) << "\n";
    human << "P99 (us),"      << to_us(calculate_percentile(data_copy, 99)) << "\n";

    // 每筆樣本：ns / us / ms 三欄
    human << "ns,us,ms\n";
    human.setf(std::ios::fixed);  // 固定小數點
    human.precision(3);           // 3 位小數
    for (long ns : data_copy) {
        double us = ns / 1000.0;
        double ms = ns / 1'000'000.0;
        human << ns << "," << us << "," << ms << "\n";
    }

}

//not using now
void LatencyMonitor::export_symbol_csv(const std::string& filename) const {
    std::lock_guard<std::mutex> lock(mtx);
    std::ofstream file(filename);

    if (symbol_samples.empty()) {
        file << "No symbol data recorded.\n";
        return;
    }

    for (const auto& pair : symbol_samples) {
        file << "Symbol," << pair.first << "\n";
        file << "Total Orders," << pair.second.size() << "\n";
        file << "Average (ns)," << calculate_average(pair.second) << "\n";
        file << "Median (ns)," << calculate_median(pair.second) << "\n";
        file << "P90 (ns)," << calculate_percentile(pair.second, 90) << "\n";
        file << "P99 (ns)," << calculate_percentile(pair.second, 99) << "\n";
        file << "\n";
    }
}

double LatencyMonitor::average() const {
    std::lock_guard<std::mutex> lock(mtx);
    return calculate_average(samples);
}

double LatencyMonitor::median() const {
    std::lock_guard<std::mutex> lock(mtx);
    return calculate_median(samples);
}

double LatencyMonitor::p(double percentile) const {
    std::lock_guard<std::mutex> lock(mtx);
    return calculate_percentile(samples, percentile);
}

double LatencyMonitor::average_symbol(const std::string& symbol) const {
    std::lock_guard<std::mutex> lock(mtx);
    auto it = symbol_samples.find(symbol);
    if (it != symbol_samples.end()) {
        return calculate_average(it->second);
    }
    return 0.0;
}

double LatencyMonitor::median_symbol(const std::string& symbol) const {
    std::lock_guard<std::mutex> lock(mtx);
    auto it = symbol_samples.find(symbol);
    if (it != symbol_samples.end()) {
        return calculate_median(it->second);
    }
    return 0.0;
}

double LatencyMonitor::p_symbol(const std::string& symbol, double percentile) const {
    std::lock_guard<std::mutex> lock(mtx);
    auto it = symbol_samples.find(symbol);
    if (it != symbol_samples.end()) {
        return calculate_percentile(it->second, percentile);
    }
    return 0.0;
}

// 輔助函式實作
double LatencyMonitor::calculate_average(const std::vector<long>& data) {
    if (data.empty()) {
        return 0.0;
    }
    long sum = std::accumulate(data.begin(), data.end(), 0LL);
    return static_cast<double>(sum) / data.size();
}

double LatencyMonitor::calculate_median(const std::vector<long>& data) {
    if (data.empty()) {
        return 0.0;
    }
    std::vector<long> sorted_data = data; // 創建一個副本
    std::sort(sorted_data.begin(), sorted_data.end());
    size_t size = sorted_data.size();
    if (size % 2 == 0) {
        return (sorted_data[size / 2 - 1] + sorted_data[size / 2]) / 2.0;
    } else {
        return sorted_data[size / 2];
    }
}

// 修正 calculate_percentile 函式
double LatencyMonitor::calculate_percentile(const std::vector<long>& data, double percentile) {
    if (data.empty()) {
        return 0.0;
    }
    std::vector<long> sorted_data = data; // 創建一個副本
    std::sort(sorted_data.begin(), sorted_data.end());
    double index = (percentile / 100.0) * (sorted_data.size() - 1);
    size_t floor_index = static_cast<size_t>(index);
    double fractional_part = index - floor_index;
    if (floor_index >= sorted_data.size() - 1) {
        return sorted_data.back();
    }
    return sorted_data[floor_index] + (sorted_data[floor_index + 1] - sorted_data[floor_index]) * fractional_part;
}
