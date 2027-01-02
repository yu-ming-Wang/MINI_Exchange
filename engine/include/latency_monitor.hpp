#pragma once
#include <vector>
#include <string>
#include <unordered_map>
#include <mutex>
#include <fstream>

class LatencyMonitor {
public:
    void record(long ns);
    void record_symbol(const std::string& symbol, long ns);

    void export_csv(const std::string& filename) const;
    void export_symbol_csv(const std::string& filename) const;


    // 新增的功能：計算並回傳延遲統計數據
    double average() const;
    double median() const;
    double p(double percentile) const;
    double average_symbol(const std::string& symbol) const;
    double median_symbol(const std::string& symbol) const;
    double p_symbol(const std::string& symbol, double percentile) const;



private:
    mutable std::mutex mtx;
    std::vector<long> samples;   // total latency
    std::unordered_map<std::string, std::vector<long>> symbol_samples; // every symbol latency

    // 輔助函式，用於計算給定資料集的統計數據
    static double calculate_average(const std::vector<long>& data);
    static double calculate_median(const std::vector<long>& data);
    static double calculate_percentile(const std::vector<long>& data, double percentile);

};
