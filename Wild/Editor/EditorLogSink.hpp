#pragma once

#include <spdlog/details/log_msg.h>
#include <spdlog/sinks/base_sink.h>

#include <chrono>
#include <ctime>
#include <deque>
#include <memory>
#include <mutex>
#include <string>
#include <vector>

namespace Wild
{
    class EditorLogSink final : public spdlog::sinks::base_sink<std::mutex>
    {
      public:
        struct Entry
        {
            spdlog::level::level_enum level = spdlog::level::info;
            char time[9] = "00:00:00"; // HH:MM:SS, local time
            std::string text;
        };

        static constexpr size_t MaxPending = 4096;

        static std::shared_ptr<EditorLogSink>& Instance()
        {
            static std::shared_ptr<EditorLogSink> instance = std::make_shared<EditorLogSink>();
            return instance;
        }

        void Drain(std::vector<Entry>& out)
        {
            std::lock_guard<std::mutex> lock(mutex_);
            for (auto& entry : m_pending)
                out.push_back(std::move(entry));
            m_pending.clear();
        }

      protected:
        void sink_it_(const spdlog::details::log_msg& msg) override
        {
            // Only the payload: the panel shows the time from the entry
            std::string text(msg.payload.data(), msg.payload.size());
            while (!text.empty() && (text.back() == '\n' || text.back() == '\r'))
                text.pop_back();

            Entry entry;
            entry.level = msg.level;
            entry.text = std::move(text);

            const std::time_t seconds = std::chrono::system_clock::to_time_t(msg.time);
            std::tm local{};
#ifdef _WIN32
            localtime_s(&local, &seconds);
#else
            localtime_r(&seconds, &local);
#endif
            std::strftime(entry.time, sizeof(entry.time), "%H:%M:%S", &local);

            if (m_pending.size() >= MaxPending) m_pending.pop_front();
            m_pending.push_back(std::move(entry));
        }

        void flush_() override {}

      private:
        std::deque<Entry> m_pending;
    };
} // namespace Wild
