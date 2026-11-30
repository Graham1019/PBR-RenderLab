#include "benchmark.hpp"

#include <glad/gl.h>

#include <algorithm>
#include <array>
#include <chrono>
#include <cmath>
#include <fstream>
#include <iomanip>
#include <limits>
#include <locale>
#include <numeric>
#include <ostream>
#include <sstream>
#include <stdexcept>
#include <string_view>
#include <utility>
#include <variant>
#include <vector>

namespace renderlab {
namespace {
using Clock = std::chrono::steady_clock;
using Milliseconds = std::chrono::duration<double, std::milli>;
constexpr int poolSize = 8;
constexpr int delayFrames = 3;

enum class Timer { None, Elapsed, Timestamp };
enum class Status { Unavailable, Skipped, Pending, Valid, Invalid };

const char* name(Timer timer) {
    switch (timer) {
    case Timer::Elapsed: return "GL_TIME_ELAPSED";
    case Timer::Timestamp: return "GL_TIMESTAMP_pair";
    default: return "unavailable";
    }
}
const char* name(Status status) {
    switch (status) {
    case Status::Unavailable: return "unavailable";
    case Status::Skipped: return "ring_full";
    case Status::Pending: return "pending";
    case Status::Valid: return "valid";
    default: return "invalid_counter";
    }
}

struct Frame {
    std::optional<double> wall, cpu, gpu;
    Status status = Status::Unavailable;
};
struct Slot {
    int frame = -1;
    int issuedTick{};
    Clock::time_point issuedAt;
};
struct Stats {
    std::string_view key;
    std::size_t valid{};
    std::optional<double> mean, median, p95;
};

Stats summarize(std::string_view key, const std::vector<Frame>& frames, std::optional<double> Frame::*member) {
    std::vector<double> values;
    values.reserve(frames.size());
    for (const auto& frame : frames)
        if (frame.*member) values.push_back(*(frame.*member));
    Stats result{key, values.size(), {}, {}, {}};
    if (values.empty()) return result;
    std::sort(values.begin(),values.end());
    result.mean = std::accumulate(values.begin(),values.end(),0.0) / values.size();
    result.median = .5 * (values[(values.size()-1)/2] + values[values.size()/2]);
    result.p95 = values[static_cast<std::size_t>(std::ceil(.95 * values.size()))-1];
    return result;
}

std::string jsonText(std::string_view value) {
    std::ostringstream out;
    out << '"';
    for (unsigned char c : value) {
        switch (c) {
        case '"': out << "\\\""; break;
        case '\\': out << "\\\\"; break;
        case '\b': out << "\\b"; break;
        case '\f': out << "\\f"; break;
        case '\n': out << "\\n"; break;
        case '\r': out << "\\r"; break;
        case '\t': out << "\\t"; break;
        default:
            if (c < 32) out << "\\u00" << std::hex << std::setw(2) << std::setfill('0') << int(c);
            else out << static_cast<char>(c);
        }
    }
    out << '"';
    return out.str();
}
std::string csvText(std::string_view value) {
    std::string escaped = "\"";
    for (char c : value) {
        if (c == '"') escaped += '"';
        escaped += c;
    }
    return escaped + '"';
}
std::string number(std::optional<double> x, bool csv) {
    if (!x) return csv ? "" : "null";
    std::ostringstream out;
    out.imbue(std::locale::classic());
    out << std::setprecision(12) << *x;
    return out.str();
}
using MetaValue = std::variant<std::string,int,bool>;
using Metadata = std::vector<std::pair<std::string_view, MetaValue>>;
std::string metaText(const MetaValue& value, bool csv) {
    if (const auto* s = std::get_if<std::string>(&value)) return csv ? csvText(*s) : jsonText(*s);
    if (const auto* n = std::get_if<int>(&value)) return std::to_string(*n);
    return std::get<bool>(value) ? "true" : "false";
}

void writeJson(std::ostream& out, const Metadata& meta, const std::array<Stats,3>& stats,
               const std::vector<Frame>& frames) {
    out << "{\n  \"metadata\": {";
    for (std::size_t i=0; i<meta.size(); ++i) {
        const auto& [key,value] = meta[i];
        out << (i ? ",\n    " : "\n    ") << jsonText(key) << ": " << metaText(value,false);
    }
    out << "\n  },\n  \"summary\": {";
    for (std::size_t i=0; i<stats.size(); ++i) {
        const auto& s = stats[i];
        out << (i ? ",\n    " : "\n    ") << jsonText(s.key) << ": {\"valid\": " << s.valid
            << ", \"mean\": " << number(s.mean,false) << ", \"median\": " << number(s.median,false)
            << ", \"p95\": " << number(s.p95,false) << '}';
    }
    out << "\n  },\n  \"frames\": [";
    for (std::size_t i=0; i<frames.size(); ++i) {
        const auto& f = frames[i];
        out << (i ? ",\n    " : "\n    ") << "{\"frame\": " << i << ", \"cpu_submit_ms\": " << number(f.cpu,false)
            << ", \"gpu_ms\": " << number(f.gpu,false) << ", \"wall_interval_ms\": " << number(f.wall,false)
            << ", \"gpu_status\": " << jsonText(name(f.status)) << '}';
    }
    out << "\n  ]\n}\n";
}

void writeCsv(std::ostream& out, const Metadata& meta, const std::array<Stats,3>& stats,
              const std::vector<Frame>& frames) {
    // Each record has twelve columns. Empty timing fields designate missing samples.
    out << "record,name,value,valid,mean,median,p95,frame,cpu_submit_ms,gpu_ms,wall_interval_ms,gpu_status\n";
    for (const auto& [key,value] : meta)
        out << "metadata," << key << ',' << metaText(value,true) << ",,,,,,,,,\n";
    for (const auto& s : stats)
        out << "summary," << s.key << ",," << s.valid << ',' << number(s.mean,true) << ',' << number(s.median,true)
            << ',' << number(s.p95,true) << ",,,,,\n";
    for (std::size_t i=0; i<frames.size(); ++i) {
        const auto& f = frames[i];
        out << "frame,,,,,,," << i << ',' << number(f.cpu,true) << ',' << number(f.gpu,true) << ','
            << number(f.wall,true) << ',' << name(f.status) << '\n';
    }
}
} // namespace

struct Benchmark::State {
    BenchmarkInfo info;
    std::vector<Frame> frames;
    Timer timer = Timer::None;
    GLint elapsedBits{}, timestampBits{};
    std::array<GLuint,2*poolSize> ids{};
    std::array<Slot,poolSize> slots{};
    int count{}, tick{}, active = -1;
    bool measuring = false;
    Clock::time_point cpuStart;

    ~State() {
        if (active >= 0 && timer == Timer::Elapsed) glEndQuery(GL_TIME_ELAPSED);
        if (count) glDeleteQueries(count,ids.data());
    }
};

Benchmark::Benchmark(BenchmarkInfo info) : state_(std::make_unique<State>()) {
    auto& s = *state_;
    if (info.width <= 0 || info.height <= 0 || info.warmup < 0 || info.samples <= 0)
        throw std::invalid_argument("Invalid benchmark dimensions or frame counts");
    s.info = std::move(info);
    s.frames.reserve(s.info.samples);
    if (!GLAD_GL_VERSION_3_3 || !glGetQueryiv || !glGenQueries || !glDeleteQueries ||
        !glGetQueryObjectiv || !glGetQueryObjectui64v) return;
    glGetQueryiv(GL_TIME_ELAPSED,GL_QUERY_COUNTER_BITS,&s.elapsedBits);
    glGetQueryiv(GL_TIMESTAMP,GL_QUERY_COUNTER_BITS,&s.timestampBits);
    GLint active{};
    glGetQueryiv(GL_TIME_ELAPSED,GL_CURRENT_QUERY,&active);
    if (s.elapsedBits > 0 && s.elapsedBits <= 64 && !active && glBeginQuery && glEndQuery)
        s.timer = Timer::Elapsed;
    else if (s.timestampBits > 0 && s.timestampBits <= 64 && glQueryCounter)
        s.timer = Timer::Timestamp;
    if (s.timer != Timer::None) {
        s.count = s.timer == Timer::Elapsed ? poolSize : poolSize*2;
        glGenQueries(s.count,s.ids.data());
        if (std::find(s.ids.begin(),s.ids.begin()+s.count,0u) != s.ids.begin()+s.count)
            throw std::runtime_error("Failed to allocate GPU timer queries");
    }
}
Benchmark::~Benchmark() = default;
Benchmark::Benchmark(Benchmark&&) noexcept = default;
Benchmark& Benchmark::operator=(Benchmark&&) noexcept = default;

bool Benchmark::hasPending() const {
    const auto& s = *state_;
    return std::any_of(s.slots.begin(),s.slots.end(),[](const Slot& slot){ return slot.frame >= 0; });
}

void Benchmark::poll() {
    auto& s = *state_;
    if (s.measuring) throw std::logic_error("Cannot collect a query while submitting a benchmark frame");
    ++s.tick;
    for (int i=0; i<poolSize; ++i) {
        auto& slot = s.slots[i];
        if (slot.frame < 0 || s.tick-slot.issuedTick < delayFrames) continue;
        const GLuint first = s.ids[i];
        const GLuint last = s.timer == Timer::Elapsed ? first : s.ids[poolSize+i];
        GLint ready{};
        glGetQueryObjectiv(last,GL_QUERY_RESULT_AVAILABLE,&ready);
        if (!ready) continue;
        // Both members of a timestamp pair must be available before reading either.
        if (first != last) {
            glGetQueryObjectiv(first,GL_QUERY_RESULT_AVAILABLE,&ready);
            if (!ready) continue;
        }
        GLuint64 stop{}, start{};
        glGetQueryObjectui64v(last,GL_QUERY_RESULT,&stop);
        if (last != first) glGetQueryObjectui64v(first,GL_QUERY_RESULT,&start);
        auto& frame = s.frames[slot.frame];
        frame.status = Status::Invalid;
        const int bits = s.timer == Timer::Elapsed ? s.elapsedBits : s.timestampBits;
        const double rangeNs = std::ldexp(1.0,bits);
        const double wallNs = std::chrono::duration<double,std::nano>(Clock::now()-slot.issuedAt).count();
        // Reject reversed, zero-granularity, saturated and potentially overflowing values.
        const GLuint64 maximum = bits == 64 ? std::numeric_limits<GLuint64>::max() : (GLuint64{1}<<bits)-1;
        if (stop > start && stop < maximum && wallNs < rangeNs) {
            frame.gpu = static_cast<double>(stop-start) * 1.e-6;
            frame.status = Status::Valid;
        }
        slot.frame = -1;
    }
}

void Benchmark::begin(int frameIndex, std::optional<double> wallIntervalMs) {
    auto& s = *state_;
    if (s.measuring || frameIndex < 0 || frameIndex >= s.info.samples ||
        static_cast<std::size_t>(frameIndex) != s.frames.size())
        throw std::logic_error("Benchmark frames must be consecutive and paired with end()");
    if (wallIntervalMs && (!std::isfinite(*wallIntervalMs) || *wallIntervalMs < 0))
        throw std::invalid_argument("Invalid wall-clock frame interval");
    poll();
    auto& frame = s.frames.emplace_back();
    frame.wall = wallIntervalMs;
    if (s.timer != Timer::None) {
        const auto free = std::find_if(s.slots.begin(),s.slots.end(),[](const Slot& slot){ return slot.frame < 0; });
        frame.status = Status::Skipped;
        if (free != s.slots.end()) {
            s.active = static_cast<int>(free-s.slots.begin());
            *free = {frameIndex,s.tick,Clock::now()};
            if (s.timer == Timer::Elapsed) glBeginQuery(GL_TIME_ELAPSED,s.ids[s.active]);
            else glQueryCounter(s.ids[s.active],GL_TIMESTAMP);
            frame.status = Status::Pending;
        }
    }
    s.measuring = true;
    s.cpuStart = Clock::now();
}

void Benchmark::end() {
    auto& s = *state_;
    const auto stop = Clock::now();
    if (!s.measuring) throw std::logic_error("Missing benchmark begin()");
    s.frames.back().cpu = Milliseconds(stop-s.cpuStart).count();
    if (s.active >= 0) {
        if (s.timer == Timer::Elapsed) glEndQuery(GL_TIME_ELAPSED);
        else glQueryCounter(s.ids[poolSize+s.active],GL_TIMESTAMP);
        s.active = -1;
    }
    s.measuring = false;
}

void Benchmark::write(const std::filesystem::path& path) const {
    const auto& s = *state_;
    if (s.measuring || s.frames.size() != static_cast<std::size_t>(s.info.samples))
        throw std::logic_error("Incomplete CPU benchmark samples");
    auto count = [&](Status status) {
        return static_cast<int>(std::count_if(s.frames.begin(),s.frames.end(),
                                               [status](const Frame& f){ return f.status == status; }));
    };
    const auto& b = s.info;
    const Metadata meta{
        {"source_sha",b.sourceSha}, {"build_config",b.buildConfig}, {"device",b.device}, {"vendor",b.vendor},
        {"gl_version",b.glVersion}, {"preset",b.preset}, {"parameters",b.parameters},
        {"framebuffer_width",b.width}, {"framebuffer_height",b.height}, {"warmup_frames",b.warmup},
        {"sample_frames",b.samples}, {"vsync_requested",b.vsyncRequested}, {"vsync_observed",std::string("unknown")},
        {"gpu_timer",std::string(name(s.timer))}, {"elapsed_counter_bits",s.elapsedBits}, {"timestamp_counter_bits",s.timestampBits},
        {"gpu_ring_size",poolSize}, {"gpu_poll_delay_frames",delayFrames}, {"gpu_ring_full",count(Status::Skipped)},
        {"gpu_pending",count(Status::Pending)}, {"gpu_invalid",count(Status::Invalid)}, {"gpu_unavailable",count(Status::Unavailable)},
        {"measurement_scope",std::string("CPU submit and GPU render passes exclude event poll, UI, readback and swap; wall interval spans frame starts")}
    };
    const std::array stats{summarize("cpu_submit_ms",s.frames,&Frame::cpu), summarize("gpu_ms",s.frames,&Frame::gpu),
                           summarize("wall_interval_ms",s.frames,&Frame::wall)};
    const bool csv = path.extension() == ".csv";
    if (!csv && path.extension() != ".json") throw std::invalid_argument("Benchmark output requires .csv or .json");
    std::ofstream out;
    out.exceptions(std::ios::badbit|std::ios::failbit);
    out.open(path,std::ios::binary);
    out.imbue(std::locale::classic());
    if (csv) writeCsv(out,meta,stats,s.frames);
    else writeJson(out,meta,stats,s.frames);
    out.close();
}
} // namespace renderlab
