// The real buzzer driver, song and radio decoder against a model of TIM7 and PF13: radio bytes in, the
// edges on the buzzer pin out. With an argument also writes the edges: "robot_id time_us level"
#undef NDEBUG
#include <cassert>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <vector>

#include "devices/nrfm_decoder/nrfm_decoder.hpp"
#include "drivers/buzzer/song.hpp"
#include "drivers/driver_manager.hpp"

using namespace drivers::buzzer;

FakeTim fake_tim7;
FakeGpio fake_gpiof;
bool fake_irq_enabled;
static uint64_t now_us;
uint32_t HAL_GetTick() { return now_us / 1000; }
extern "C" void TIM7_IRQHandler();
namespace drivers { Buzzer buzzer_drv; }

struct Edge { uint64_t t; bool high; };
static std::vector<Edge> edges;
static bool pin;
static uint32_t irq_delay_us;  // by a longer interrupt of a higher priority

static void take_pin()
{
    if (!fake_gpiof.BSRR) return;
    const bool level = fake_gpiof.BSRR & GPIO_PIN_13;
    assert(fake_gpiof.BSRR == (level ? GPIO_PIN_13 : GPIO_PIN_13 << 16));  // no other pin of the port
    fake_gpiof.BSRR = 0;
    if (level != pin) edges.push_back({now_us, level});
    pin = level;
}

static void run_us(uint64_t duration)
{
    const uint64_t end = now_us + duration;
    while (now_us < end)
    {
        if (!(TIM7->CR1 & TIM_CR1_CEN)) { now_us = end; break; }
        const uint64_t left = TIM7->ARR + 1ULL - TIM7->CNT;
        assert(TIM7->CNT <= TIM7->ARR);
        if (now_us + left > end) { TIM7->CNT += end - now_us; now_us = end; break; }
        now_us += left;
        TIM7->CNT = irq_delay_us;
        now_us += irq_delay_us;
        do
        {
            assert(fake_irq_enabled);
            TIM7->EGR = 0;
            TIM7_IRQHandler();
            take_pin();
            if (TIM7->EGR & TIM_EGR_UG) TIM7->CNT = 0;
        } while (TIM7->EGR & TIM_EGR_UG);
    }
}

static devices::robot::Robot robot;
static drivers::gpio::GPIOOutputDriver led;
static devices::nrfm_decoder::NRFMDecoderConfig config{robot, led};
static devices::nrfm_decoder::NRFMDecoder *decoder;

enum { KU = 0x20, KF = 0x40 };
// The bytes on air of the 0x0F format: type and id, velx, vely, turn, kicker and dribbler levels, flags
static void radio(uint8_t id, uint8_t flags, uint8_t len = 6, uint8_t type = 0xF)
{
    uint8_t data[32] = {uint8_t(type << 4 | id), 1, 2, 3, 0xF0, flags};
    decoder->nrfm_rx_callback(data, len);
}

static void boot(uint8_t id)
{
    now_us += 5000000;
    fake_tim7 = {};
    edges.clear();
    pin = false;
    irq_delay_us = 0;
    drivers::buzzer_drv = Buzzer();
    drivers::buzzer_drv.init();
    fake_tim7.EGR = 0;
    take_pin();
    robot = {};
    robot.robot_id = id;
    delete decoder;
    decoder = new devices::nrfm_decoder::NRFMDecoder(config);
}

static bool playing() { return drivers::buzzer_drv.is_song_playing(); }

// Every note sounds at its time with its pitch and loudness, and the rests are silent
static void check_voice(const Voice &voice, uint64_t t0, size_t first = 0)
{
    size_t e = 0;
    while (e < edges.size() && edges[e].t < t0 + voice.notes[first].start_ms * 1000ULL) e++;
    for (size_t n = first; n < voice.count; n++)
    {
        const Note &note = voice.notes[n];
        const uint64_t a = t0 + note.start_ms * 1000ULL, b = a + note.duration_ms * 1000ULL;
        std::vector<Edge> in;
        while (e < edges.size() && edges[e].t < b + 3000) in.push_back(edges[e++]);
        assert(in.size() > 20 && in.front().high && !in.back().high);
        assert(in.front().t - a <= 3000 && in.back().t + 6000 >= b);
        const size_t periods = in.size() / 2 - 1;
        const double period = double(in[2 * periods].t - in[0].t) / periods;
        const double cents = 1200 * std::log2(1e6 / period / note.freq_Hz);
        assert(std::fabs(cents) < 5);
        assert(std::fabs((in[1].t - in[0].t) / period - note.duty_percent / 100.0) < 0.01);
    }
    assert(e == edges.size());
}

int main(int argc, char **argv)
{
    FILE *out = argc > 1 ? std::fopen(argv[1], "w") : nullptr;

    for (uint8_t id = 0; id < 8; id++)  // the whole song, started by a kick to robot 5
    {
        boot(id);
        run_us(100000);
        radio(5, 0);
        assert(!playing() && edges.empty());
        radio(5, KF);
        const uint64_t t0 = now_us / 1000 * 1000;
        assert(playing());
        for (int i = 0; i < 9500; i++)  // the kick is held to the end and beyond: the song plays once
        {
            run_us(10000);
            radio(i % 8, i % 8 == 5 ? KF : 0);
        }
        assert(!playing() && !pin && !(TIM7->CR1 & TIM_CR1_CEN));
        check_voice(song_voices[id % song_voice_count], t0);
        if (out && id < song_voice_count)
            for (const Edge &e : edges) std::fprintf(out, "%d %llu %d\n", id, (unsigned long long)(e.t - t0), e.high);
        radio(5, 0);
        radio(5, KF);
        assert(playing());  // and once more after a release
    }

    boot(1);  // a second kick doesn't restart, a chip kick stops
    radio(1, KF);
    run_us(2000000);
    const size_t before = edges.size();
    radio(1, 0);
    radio(2, KF);
    run_us(500000);
    assert(playing() && edges.size() > before);
    radio(3, KU);
    run_us(5000);
    assert(!playing() && !pin && !(TIM7->CR1 & TIM_CR1_CEN));

    boot(2);  // what isn't a kick
    radio(2, 0x9F);              // every other flag, the autokicks too
    radio(2, KF, 5);             // wrong length
    radio(2, KF, 6, 0xA);        // another packet type
    uint8_t phantom[32] = {0xF2, 0xF2, 0xF2, 0xF2, 0xF2, 0xF2};
    decoder->nrfm_rx_callback(phantom, 6);
    robot.locked = true;
    radio(2, KF);                // the menu is open
    assert(!playing());
    robot.locked = false;
    radio(2, KF, 6, 0x0);        // the old format starts it as well
    assert(playing());

    boot(3);  // the robot still drives by its own packets only, and never charges or kicks
    radio(4, KF | 0x02);
    assert(robot.velocity_commands == 0);
    radio(3, KF | 0x02);
    assert(robot.velocity_commands == 1);
    assert(robot.kicker_setting == 0 && robot.kicker_mode == devices::robot::DISABLED);

    boot(1);  // the alarm wins, then the song goes on from the right place
    radio(1, KF);
    const uint64_t t0 = now_us / 1000 * 1000;
    run_us(3000000);
    drivers::buzzer_drv.set_drive_alarm(true);
    edges.clear();
    run_us(1000000);
    assert(edges.size() > 1090 && edges.size() < 1120);  // 554 Hz
    drivers::buzzer_drv.set_drive_alarm(false);
    run_us(2100000);
    drivers::buzzer_drv.set_drive_alarm(false);
    const Voice &bass = song_voices[1];
    size_t next = 0;
    while (t0 + bass.notes[next].start_ms * 1000ULL < now_us + 5000) next++;
    while (now_us < t0 + bass.notes[next].start_ms * 1000ULL - 5000) run_us(1000);
    edges.clear();
    run_us(90000000);
    check_voice(bass, t0, next);

    boot(1);  // and the alarm without a song, as before
    drivers::buzzer_drv.set_drive_alarm(true);
    run_us(1000000);
    assert(edges.size() > 1090 && edges.size() < 1120);
    run_us(2500000);
    drivers::buzzer_drv.set_drive_alarm(false);
    run_us(1000);
    assert(!pin && !(TIM7->CR1 & TIM_CR1_CEN));

    boot(0);  // interrupts late by more than a phase don't hang the timer
    irq_delay_us = 500;
    radio(0, KF);
    run_us(95000000);
    assert(!playing() && !pin);

    if (out) std::fclose(out);
    std::puts("song tests passed (mock timer, pin and radio)");
}
