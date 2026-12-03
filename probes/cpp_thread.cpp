#include <iostream>
#include <thread>
#include <mutex>

std::mutex output_mutex;

int main() {
    std::thread worker([] {
        std::lock_guard<std::mutex> lock(output_mutex);
        std::cout << "starry-probe: cpp-thread-ok\n";
    });

    worker.join();
    std::cout << "starry-probe: join-ok\n";
    return 0;
}
