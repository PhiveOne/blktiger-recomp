/* Black Tiger YM2203 bridge: two ymfm::ym2203 behind a C interface (after ajax-recomp's ajax_ym.cpp, itself from
 * toaplanrecomp's tp011_ym.cpp). A chip makes one sample per 12 input clocks, as in MAME. Its two timers are counted in
 * input clocks; a run stops at the sample in which a timer ends, and the timer's next period counts from its exact end,
 * so the music's tempo does not drift by the sample grid. */
#include "bt_ym.h"
#include "ymfm.h"
#include "ymfm_opn.h"
#include <algorithm>
#include <cstring>
#include <vector>

namespace {
void (*g_irq)(int);

class Chip : public ymfm::ymfm_interface
{
public:
    explicit Chip(bool irq) : m_chip(*this), m_has_irq(irq)
    {
        m_chip.set_fidelity(ymfm::OPN_FIDELITY_MED);
        clear();
    }
    void ymfm_set_timer(uint32_t tnum, int32_t duration) override
    {
        if (tnum > 1) return;
        m_active[tnum] = duration >= 0;
        if (duration >= 0) m_end[tnum] = m_now + (uint64_t)duration;
    }
    void ymfm_set_busy_end(uint32_t clocks) override { m_busy_end = m_clock + clocks; }
    bool ymfm_is_busy() override { return m_clock < m_busy_end; }
    void ymfm_update_irq(bool asserted) override { if (m_has_irq && g_irq) g_irq(asserted ? 1 : 0); }
    void reset() { m_chip.reset(); clear(); }
    void write(uint32_t offset, uint8_t data) { m_chip.write(offset, data); }
    uint8_t read(uint32_t offset) { return m_chip.read(offset); }
    uint64_t next_timer() const
    {
        uint64_t next = UINT64_MAX;
        for (int t = 0; t < 2; t++) if (m_active[t]) next = std::min(next, m_end[t]);
        return next;
    }
    void run(int32_t *sums, uint32_t count)
    {
        ymfm::ym2203::output_data out[64];
        while (count) {
            uint32_t n = std::min<uint32_t>(count, 64);
            const uint64_t next = next_timer();
            if (next != UINT64_MAX) {
                const uint64_t until = next > m_clock ? (next - m_clock + BT_YM_STEP - 1) / BT_YM_STEP : 1;
                n = (uint32_t)std::min<uint64_t>(n, until);
            }
            m_chip.generate(out, n);
            for (uint32_t i = 0; i < n; i++, sums++)
                for (uint32_t k = 0; k < ymfm::ym2203::OUTPUTS; k++) *sums += out[i].data[k];
            m_clock += (uint64_t)n * BT_YM_STEP;
            count -= n;
            for (int t = 0; t < 2; t++)
                if (m_active[t] && m_clock >= m_end[t]) {
                    m_active[t] = 0;
                    m_now = m_end[t];
                    m_engine->engine_timer_expired((uint32_t)t);
                }
            m_now = m_clock;
        }
    }
    void save(std::vector<uint8_t> &data)
    {
        static std::vector<uint8_t> chip;           /* (ymfm empties the buffer it is given) */
        ymfm::ymfm_saved_state state(chip, true);
        m_chip.save_restore(state);
        data.insert(data.end(), chip.begin(), chip.end());
        const Tail tail = {m_clock, m_busy_end, {m_end[0], m_end[1]}, {m_active[0], m_active[1]}};
        const uint8_t *p = reinterpret_cast<const uint8_t *>(&tail);
        data.insert(data.end(), p, p + sizeof tail);
    }
    void load(const uint8_t *buffer, size_t size)
    {
        std::vector<uint8_t> data(buffer, buffer + size - sizeof(Tail));
        Tail tail;
        std::memcpy(&tail, buffer + size - sizeof tail, sizeof tail);
        ymfm::ymfm_saved_state state(data, false);
        m_chip.save_restore(state);
        m_now = m_clock = tail.clock; m_busy_end = tail.busy_end;
        for (int t = 0; t < 2; t++) { m_end[t] = tail.end[t]; m_active[t] = tail.active[t]; }
    }
private:
    struct Tail { uint64_t clock, busy_end, end[2]; int32_t active[2]; };
    void clear()
    {
        m_clock = m_now = m_busy_end = 0;
        m_active[0] = m_active[1] = 0;
        m_end[0] = m_end[1] = 0;
    }
    ymfm::ym2203 m_chip;
    bool m_has_irq;
    uint64_t m_clock = 0, m_now = 0, m_busy_end = 0, m_end[2] = {};
    int32_t m_active[2] = {};
};
Chip g_chip[2] = {Chip(true), Chip(false)};
}

extern "C" void bt_ym_set_irq(void (*callback)(int)) { g_irq = callback; }
extern "C" void bt_ym_reset(void) { g_chip[0].reset(); g_chip[1].reset(); }
extern "C" void bt_ym_write(int chip, uint32_t offset, uint8_t data) { g_chip[chip & 1].write(offset, data); }
extern "C" uint8_t bt_ym_read(int chip, uint32_t offset) { return g_chip[chip & 1].read(offset); }
extern "C" uint64_t bt_ym_next_timer(void) { return std::min(g_chip[0].next_timer(), g_chip[1].next_timer()); }
extern "C" void bt_ym_run(int chip, int32_t *sums, uint32_t count) { g_chip[chip & 1].run(sums, count); }
extern "C" size_t bt_ym_save(uint8_t *buffer, size_t capacity)
{
    static std::vector<uint8_t> data;                 /* kept: a rewind snapshot allocates nothing after the first */
    data.clear();
    g_chip[0].save(data);
    g_chip[1].save(data);
    if (!buffer) return data.size();
    if (capacity < data.size()) return 0;
    std::memcpy(buffer, data.data(), data.size());
    return data.size();
}
extern "C" int bt_ym_load(const uint8_t *buffer, size_t size)
{
    if (size != bt_ym_save(nullptr, 0)) return 0;
    g_chip[0].load(buffer, size / 2);
    g_chip[1].load(buffer + size / 2, size / 2);
    return 1;
}
