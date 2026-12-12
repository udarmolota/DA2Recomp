#pragma once

#include <fmt/core.h>
#include <string_view>

namespace da2::log
{
    enum class Level { Trace, Info, Warn, Error };

    void Init(const std::filesystem::path& path);
    void Write(Level level, std::string_view message);
    bool TraceEnabled();
}

#define LOGT(...) do { if (::da2::log::TraceEnabled()) ::da2::log::Write(::da2::log::Level::Trace, fmt::format(__VA_ARGS__)); } while (0)
#define LOGI(...) ::da2::log::Write(::da2::log::Level::Info, fmt::format(__VA_ARGS__))
#define LOGW(...) ::da2::log::Write(::da2::log::Level::Warn, fmt::format(__VA_ARGS__))
#define LOGE(...) ::da2::log::Write(::da2::log::Level::Error, fmt::format(__VA_ARGS__))
