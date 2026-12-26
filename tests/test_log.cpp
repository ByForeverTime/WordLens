#include "log/log.hpp"
#include "test_util.hpp"

#include <filesystem>
#include <fstream>
#include <iterator>
#include <string>

using wordlens::base::Logger;

// 基础库日志：默认关闭，关闭时零文件写入；开启后按级别写文件。
void test_log() {
    auto& lg = Logger::instance();
    CHECK(!lg.enabled());

    const auto tmp = std::filesystem::temp_directory_path() / "wordlens_log_ut.log";
    std::error_code ec;
    std::filesystem::remove(tmp, ec);
    lg.setPath(tmp);

    lg.setEnabled(false);
    WL_LOG_INFO(L"disabled %d", 1);
    CHECK(!std::filesystem::exists(tmp));

    lg.setEnabled(true);
    WL_LOG_INFO(L"enabled %d", 42);
    CHECK(std::filesystem::exists(tmp));
    std::ifstream in(tmp);
    std::string content((std::istreambuf_iterator<char>(in)), std::istreambuf_iterator<char>());
    CHECK(content.find("enabled 42") != std::string::npos);
    CHECK(content.find("[INFO ]") != std::string::npos);

    lg.setEnabled(false);
    std::filesystem::remove(tmp, ec);
}
