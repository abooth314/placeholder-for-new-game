#include "../tools/typed_lab_wait.hpp"
#include <algorithm>
#include <array>
#include <cmath>
#include <iostream>
#include <stdexcept>
#include <type_traits>

// Standalone timing smoke test; no GPU, World, model, file output, global timer
// resolution setting or busy-spin. Runs64 waits per available mode. Observed
// medians describe this run only; no speed ratio/latency bound is asserted.
namespace {
using curved::activation_lab::PollWait;
using Clock=std::chrono::steady_clock;
constexpr unsigned samples=64;
unsigned checks=0;
void require(bool value,const char *message){++checks;if(!value)throw std::runtime_error(message);}
void measure(PollWait &wait,const char *label) {
    require(wait.wait_count()==0&&wait.wait_seconds()==0,"New polling wait has nonzero accounting");
    std::array<double,samples> milliseconds{};const auto started=Clock::now();
    for(auto &value:milliseconds) {
        const auto before=Clock::now();wait.pause();
        value=std::chrono::duration<double,std::milli>(Clock::now()-before).count();
        require(std::isfinite(value)&&value>=0,"Measured wait duration is invalid");
    }
    const double wall=std::chrono::duration<double>(Clock::now()-started).count();
    std::sort(milliseconds.begin(),milliseconds.end());
    const double median=.5*(milliseconds[samples/2-1]+milliseconds[samples/2]);
    require(wait.wait_count()==samples,"Polling wait accounting lost successful calls");
    require(std::isfinite(wait.wait_seconds())&&wait.wait_seconds()>0,"Accumulated polling duration is invalid");
    require(wait.wait_seconds()<=wall+1.e-6,"Accumulated polling duration exceeds enclosing wall time");
    std::cout<<"poll_wait mode="<<label<<" waits="<<wait.wait_count()<<" median_ms="<<median
        <<" min_ms="<<milliseconds.front()<<" max_ms="<<milliseconds.back()
        <<" accumulated_wait_seconds="<<wait.wait_seconds()<<" wall_seconds="<<wall<<'\n';
}
}
int main(){try {
    static_assert(!std::is_copy_constructible_v<PollWait>&&!std::is_move_constructible_v<PollWait>);
    std::cout.setf(std::ios::unitbuf);
    PollWait normal(false);require(!normal.high_resolution(),"Normal polling mode changed");measure(normal,"sleep_for_1ms");
#ifdef _WIN32
    PollWait high(true);require(high.high_resolution(),"Requested high-resolution mode was not retained");
    // Sharing one auto-reset timer between threads would conflate poll delays.
    // Reject the misuse before arming; the owning thread must remain usable.
    bool foreign_rejected=false;
    std::thread foreign([&]{try{high.pause();}catch(const std::logic_error&){foreign_rejected=true;}});foreign.join();
    require(foreign_rejected,"High-resolution wait accepted another polling thread");
    require(high.wait_count()==0&&high.wait_seconds()==0,"Rejected wait changed successful accounting");
    measure(high,"high_resolution_waitable_timer_1ms");
#else
    bool rejected=false;try{PollWait unavailable(true);}catch(const std::runtime_error&){rejected=true;}
    require(rejected,"Unavailable high-resolution request silently fell back");
    std::cout<<"high_resolution_mode_unavailable_on_this_platform=explicitly_rejected\n";
#endif
    std::cout<<"typed_poll_wait_checks="<<checks<<" passed; no speed ratio asserted\n";return 0;
}catch(const std::exception &error){std::cerr<<error.what()<<'\n';return 1;}}
