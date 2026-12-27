#include <chrono>
#include <condition_variable>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <map>
#include <mutex>
#include <regex>
#include <stdexcept>
#include <string>
#include <thread>
#include <vector>

int main() {
    std::vector<std::thread> threads;
    std::mutex m;
    std::condition_variable changed;
    int n = 0;
    for (int i = 0; i < 6; ++i) threads.emplace_back([&] {
        std::lock_guard g(m);
        ++n;
        changed.notify_one();
    });
    {
        std::unique_lock l(m);
        changed.wait(l, [&] { return n == 6; });
        std::cout << "timed out: " << (changed.wait_for(l, std::chrono::milliseconds(3), [] { return false; }) ? "no" : "yes") << "\n";
    }
    for (std::thread& t : threads) t.join();
    { std::ofstream("q.txt") << n << " lines\n"; }
    std::string back;
    std::getline(std::ifstream("q.txt"), back);
    std::cout << back << " " << std::filesystem::file_size("q.txt") << "\n";
    std::filesystem::create_directories("deep/er/still");
    std::filesystem::rename("q.txt", "deep/er/q.txt");
    std::map<std::string, bool> found;
    for (const auto& e : std::filesystem::recursive_directory_iterator("deep")) found[e.path().string()] = e.is_directory();
    for (const auto& [name, folder] : found) std::cout << name << (folder ? "/" : "") << "\n";
    std::cout << std::filesystem::remove_all("deep") << " removed\n";
    try {
        (void)std::vector<int>().at(3);
    } catch (const std::out_of_range&) {
        std::cout << "caught\n";
    }
    std::cout << std::regex_replace(std::string("a1b22"), std::regex("[0-9]+"), "#") << "\n";
}
