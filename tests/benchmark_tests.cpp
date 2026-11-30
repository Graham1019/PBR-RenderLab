#include "benchmark.hpp"
#include <glad/gl.h>

#include <array>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <iterator>
#include <random>
#include <stdexcept>
#include <string>
#include <string_view>

namespace {
namespace fs = std::filesystem;

void check(bool condition, const char* message) {
    if (!condition) throw std::runtime_error(message);
}

struct TempDirectory {
    fs::path path;
    TempDirectory() {
        std::random_device random;
        for (int i=0; i<8; ++i) {
            path = fs::temp_directory_path() / ("pbr-query-fixture-" + std::to_string(random()));
            if (fs::create_directory(path)) return;
        }
        throw std::runtime_error("Cannot create temporary directory for timer fixture");
    }
    ~TempDirectory() {
        std::error_code ignored;
        fs::remove_all(path,ignored);
    }
};

enum class Mode { None, Elapsed, Timestamp };
struct FakeDriver {
    Mode mode = Mode::None;
    int generated{}, deleted{}, active{}, completed{}, sampleFrame{};
    bool ready{}, startReady{};
    GLuint64 clock = GLuint64{1}<<39;
    std::array<GLuint64,17> unread{};
    std::array<int,17> issueFrame{};
} driver;

void GLAD_API_PTR queryInfo(GLenum target, GLenum pname, GLint* result) {
    if (pname == GL_CURRENT_QUERY) {
        *result = driver.active;
        return;
    }
    check(pname==GL_QUERY_COUNTER_BITS,"unsupported query capability");
    const bool supported = (target==GL_TIME_ELAPSED && driver.mode==Mode::Elapsed) ||
                           (target==GL_TIMESTAMP && driver.mode==Mode::Timestamp);
    *result = supported ? 48 : 0;
}
void GLAD_API_PTR generate(GLsizei count, GLuint* ids) {
    check(driver.generated==0 && (count==8 || count==16),"expected one bounded query pool");
    for (int i=0; i<count; ++i) ids[i]=static_cast<GLuint>(i+1);
    driver.generated=count;
}
void GLAD_API_PTR destroy(GLsizei count, const GLuint*) { driver.deleted+=count; }

void GLAD_API_PTR beginQuery(GLenum target, GLuint id) {
    check(target==GL_TIME_ELAPSED && !driver.active && !driver.unread.at(id),"nested or overwritten elapsed query");
    driver.active=static_cast<int>(id);
    driver.issueFrame[id]=driver.sampleFrame;
}
void GLAD_API_PTR endQuery(GLenum target) {
    check(target==GL_TIME_ELAPSED && driver.active,"invalid elapsed query end");
    driver.unread.at(driver.active) = GLuint64{5000000000} + (1000000 * ++driver.completed);
    driver.active=0;
}
void GLAD_API_PTR timestamp(GLuint id, GLenum target) {
    check(target==GL_TIMESTAMP && !driver.unread.at(id),"overwritten timestamp");
    driver.unread[id] = (driver.clock += 1000000);
    driver.issueFrame[id]=driver.sampleFrame;
}
void GLAD_API_PTR available(GLuint id, GLenum pname, GLint* result) {
    check(pname==GL_QUERY_RESULT_AVAILABLE && driver.unread.at(id),"invalid availability poll");
    check(driver.sampleFrame-driver.issueFrame[id]>=3,"availability polled too soon");
    *result=driver.ready && (driver.mode!=Mode::Timestamp || id>8 || driver.startReady);
}
void GLAD_API_PTR queryResult(GLuint id, GLenum pname, GLuint64* result) {
    check(driver.ready && pname==GL_QUERY_RESULT && driver.unread.at(id),"reading unavailable or duplicate result");
    check(driver.mode!=Mode::Timestamp || id>8 || driver.startReady,"reading unavailable first timestamp");
    *result=driver.unread[id];
    driver.unread[id]=0;
}

std::string read(const fs::path& path) {
    std::ifstream file(path,std::ios::binary);
    check(bool(file),"cannot read benchmark report");
    return {std::istreambuf_iterator<char>(file),std::istreambuf_iterator<char>()};
}
void contains(const std::string& file, std::string_view fragment) {
    if (file.find(fragment)==std::string::npos)
        throw std::runtime_error("Report missing expected field: " + std::string(fragment));
}

void exercise(Mode mode, const fs::path& directory) {
    driver={};
    driver.mode=mode;
    renderlab::BenchmarkInfo info;
    info.width=32;
    info.height=64;
    info.samples=12;
    info.device="fixture, \"quotes\"";
    const auto json=directory/"measurement.json", csv=directory/"measurement.csv";
    {
        renderlab::Benchmark measurement(info);
        for (int i=0; i<info.samples; ++i) {
            driver.sampleFrame=i;
            measurement.begin(i,static_cast<double>(i));
            measurement.end();
        }
        measurement.write(json);
        contains(read(json),mode==Mode::None ? "\"gpu_unavailable\": 12" : "\"gpu_pending\": 8");
        driver.ready=true;
        for (int i=0; i<4; ++i) {
            ++driver.sampleFrame;
            measurement.poll();
            // Deliberately expose the second timestamp before its partner.
            if (mode==Mode::Timestamp && !i) check(measurement.hasPending(),"first timestamp availability ignored");
            driver.startReady=true;
        }
        check(!measurement.hasPending(),"completed queries remain pending");
        measurement.write(json);
        measurement.write(csv);
    }
    check(driver.generated==driver.deleted,"query pool ownership mismatch");
    const auto j=read(json), c=read(csv);
    contains(c,"metadata,device,\"fixture, \"\"quotes\"\"\"");
    contains(j,"\"wall_interval_ms\": {\"valid\": 12, \"mean\": 5.5, \"median\": 5.5, \"p95\": 11}");
    if (mode==Mode::None) {
        check(driver.generated==0,"unavailable timer allocated queries");
        contains(j,"\"gpu_ms\": {\"valid\": 0, \"mean\": null");
        contains(c,"summary,gpu_ms,,0,,,,");
    } else {
        contains(j,"\"gpu_ring_full\": 4");
        contains(j,"\"gpu_pending\": 0");
        contains(j,"\"gpu_ms\": {\"valid\": 8");
        if (mode==Mode::Elapsed)
            contains(c,"summary,gpu_ms,,8,5004.5,5004.5,5008");
        else
            contains(c,"summary,gpu_ms,,8,1,1,1");
    }
}
} // namespace

int main() {
    GLAD_GL_VERSION_3_3=1;
    glGetQueryiv=queryInfo;
    glGenQueries=generate;
    glDeleteQueries=destroy;
    glBeginQuery=beginQuery;
    glEndQuery=endQuery;
    glQueryCounter=timestamp;
    glGetQueryObjectiv=available;
    glGetQueryObjectui64v=queryResult;
    try {
        TempDirectory directory;
        for (auto mode : {Mode::None,Mode::Elapsed,Mode::Timestamp}) exercise(mode,directory.path);
        std::cout << "CPU timer-query fixture passed unavailable, elapsed and timestamp-pair modes\n";
        return 0;
    } catch (const std::exception& error) {
        std::cerr << error.what() << '\n';
        return 1;
    }
}
