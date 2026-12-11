/* Stereo / Mono LED VU meter v2.6 - PIC16F1936, MPLAB XC8
 * 16 MHz internal oscillator, 5 V, active-high LED outputs.
 * RB7 active-low MODE button.
 * Short press: next display mode (live).
 * Long press (2 s): enter or exit scale selection.
 * Short press in scale selection: next scale (live).
 * Manual changes saved immediately; 5 s inactivity exits scale selection.
 * Default: Bar + LM3916-style VU scale.
 * Modes 5,6,7,8 use the larger smoothed level for synchronized effects.
 * HIGH = stereo, LOW = mono 20 LEDs using AN0 only.
 * Four consecutive differing samples confirm a change (30-40 ms).
 * Reset meter/peak state only on a confirmed change; no EEPROM write.
 * Mono LED 1..10 = L1..10; LED 11..20 = R1..10.
 * Each effect runs 60..180 seconds; no automatic EEPROM writes.
 * Mode 9 uses EEPROM ID 10, preserving all old mode IDs.
 * KA2281 uses a faster normal envelope, no artificial normal hold/decay.
 * KA2284 keeps the existing timing; both keep 2 V full scale.
 */
#include <xc.h>
#include <stdint.h>
#include <stdbool.h>
#define _XTAL_FREQ 16000000UL
#pragma config FOSC = INTOSC, WDTE = OFF, PWRTE = ON, MCLRE = ON
#pragma config CP = OFF, CPD = OFF, BOREN = ON, CLKOUTEN = OFF
#pragma config IESO = OFF, FCMEN = OFF
#pragma config WRT = OFF, VCAPEN = OFF, PLLEN = OFF, STVREN = ON, BORV = LO, LVP = OFF

#define HOLD_MS 500u
#define FALL_MS 82u
#define NORMAL_HOLD_MS 50u
#define NORMAL_FALL_MS 33u
#define ATTACK_TAU_MS 12u
#define RELEASE_TAU_MS 20u
#define PEAK_ATTACK_TAU_MS 8u
#define PEAK_RELEASE_TAU_MS 20u
#define HYST_ADC 3u
#define MONO_NORMAL_FALL_MS 17u
#define MONO_PEAK_FALL_MS 41u
/* 1: synchronized decorative modes 5/6/7/8; 0: independent stereo. */
#define SYNC_EFFECTS 1
/* 1: smooth LED output; 0: original digital output.
 * Disable for zero-cross optotriacs / mains drivers. */
#define SMOOTH_LED 0
#if SMOOTH_LED
#define SMOOTH_PHASES 4u
#endif
#define SCALE_COUNT 5u
#define SCALE_KA2281 3u
#define SCALE_KA2284 4u
/* Fast display profile, in loop ticks; not measured IC timing. */
#define KA2281_ATTACK_TAU 3u
#define KA2281_RELEASE_TAU 6u
#define EFFECT_COUNT 8u
#define RANDOM_MODE 8u /* zero-based menu selection */
#define MODE_COUNT 9u
#define RANDOM_MIN_S 60u
#define RANDOM_MAX_S 180u
#define RANDOM_T1_HZ (_XTAL_FREQ / 4UL / 8UL)
#define LONG_MS 2000u
#define MENU_MS 5000u
#define DEBOUNCE_MS 20u
#define JUMPER_POLL_MS 10u
#define JUMPER_CONFIRM_SAMPLES 4u
#define FLASH_PHASE_TICKS (RANDOM_T1_HZ / 4UL) /* 250 ms on, 250 ms off */
#define ALL_LEDS 0x03FFu
/* 2.00 V full scale at 5.00 V VDD, ADC thresholds rounded. */
static const uint16_t threshold[SCALE_COUNT][10] = {
    /* LM3916-style: -20,-10,-7,-5,-3,-1,0,+1,+2,+3 dB. */
    {29,92,129,163,205,258,290,325,365,409},
    /* LM3915-style: -27 to 0 dB, 3 dB per LED. */
    {18,26,36,52,73,103,145,205,290,409},
    /* LM3914-style: 10% to 100%, linear voltage. */
    {41,82,123,164,205,246,286,327,368,409},
    /* KA2281: Samsung Fig.3 10-dot mono voltage ratios (35..833 mVrms). */
    {17,30,55,77,109,154,205,289,364,409},
    /* KA2284: original -10,-5,0,+3,+6 dB anchors, interpolated in dB. */
    {65,79,95,115,154,205,244,290,344,409}
};
/* Mono: 20 thresholds, same 2 V full scale. VU interpolated in dB;
 * LOG spans -27..0 dB; linear advances 5% of full scale. */
static const uint16_t mono_threshold[SCALE_COUNT][20] = {
    {29,50,86,106,125,141,157,175,195,218,243,265,279,295,312,329,347,367,387,409},
    {18,22,25,30,35,41,49,57,68,80,94,111,130,153,181,213,250,295,347,409},
    {20,41,61,82,102,123,143,164,184,205,225,246,266,286,307,327,348,368,389,409},
    /* New mono scales: all 10 anchors retained, additional dB steps. */
    {17,21,25,30,41,55,65,77,92,109,129,154,177,205,243,289,325,364,386,409},
    {65,69,74,79,86,95,105,115,133,154,178,205,224,244,266,290,316,344,375,409}
};
/* Q5 filter state: ADC counts * 32, maximum 32736. */
typedef struct {
    uint8_t level, peak;
    uint16_t envelope, fast, level_wait, peak_wait;
#if SMOOTH_LED
    uint8_t fade_ticks; /* interpolate controlled one-step decay */
#endif
} Meter;
static Meter left, right;
static uint8_t mode, scale; /* user selection, saved to EEPROM */
static uint8_t effect_mode; /* actual effect, always 0..7 */
static bool random_running;
static uint8_t shuffle_order[EFFECT_COUNT], shuffle_pos;
static uint16_t random_t1_last, entropy_ticks;
static uint32_t random_remaining_ticks;
static uint16_t rng_state=0xACE1u;
static bool mono;
static uint8_t jumper_div, jumper_count;
static uint16_t idle, pressed_ms;
static uint8_t flash_phases;
static uint16_t flash_last;
static uint32_t flash_elapsed;
static bool scale_menu, refresh_levels;
static uint8_t debounce;
static bool stable_pressed, long_done;

#if !SMOOTH_LED
static void leds(uint16_t l, uint16_t r)
{
    uint8_t b=0, a=0, c=0;
    uint8_t i;
    for(i=0;i<6;i++) if(l & (1u<<i)) b |= (uint8_t)(1u<<(5-i));
    for(i=0;i<4;i++) if(l & (1u<<(i+6))) c |= (uint8_t)(1u<<(7-i));
    for(i=0;i<4;i++) if(r & (1u<<i)) a |= (uint8_t)(1u<<(i+2));
    if(r & 0x10u) a |= 0x80u; /* R5 RA7 */
    if(r & 0x20u) a |= 0x40u; /* R6 RA6 */
    for(i=0;i<4;i++) if(r & (1u<<(i+6))) c |= (uint8_t)(1u<<i);
    LATA=a; LATB=b; LATC=c;
}
#else
/* Two 4-phase buffers. Front is owned by ISR; main writes only the
 * inactive bank and publishes it with one atomic byte store. ISR swaps
 * only at phase zero. If a frame is still pending, skip this publication. */
static volatile uint8_t pwm_a[8], pwm_b[8], pwm_c[8];
static volatile uint8_t pwm_front, pwm_pending;
static uint8_t pwm_phase;
void __interrupt() smooth_isr(void)
{
    uint8_t i;
    INTCONbits.TMR0IF=0;
    if(pwm_phase==0u && pwm_pending) {
        pwm_front ^= SMOOTH_PHASES;
        pwm_pending=0;
    }
    i=(uint8_t)(pwm_front|pwm_phase);
    LATA=pwm_a[i]; LATB=pwm_b[i]; LATC=pwm_c[i];
    pwm_phase=(uint8_t)((pwm_phase+1u)&(SMOOTH_PHASES-1u));
}
/* Reverse four LED bits to match the descending left-row pins. */
static const uint8_t reverse4[16]={0,8,4,12,2,10,6,14,1,9,5,13,3,11,7,15};
typedef struct { uint16_t lo, hi; uint8_t duty; } SmoothRow;
typedef struct { uint8_t a,b,c; } Ports;
static Ports map_ports(uint16_t l, uint16_t r)
{
    Ports p;
    p.a=(uint8_t)(((r&0x0Fu)<<2)|((r&0x10u)<<3)|((r&0x20u)<<1));
    p.b=(uint8_t)((reverse4[l&0x0Fu]<<2)|(reverse4[(l>>4)&3u]>>2));
    p.c=(uint8_t)(((uint16_t)reverse4[l>>6]<<4)|((r>>6)&0x0Fu));
    return p;
}
static void pwm_submit(SmoothRow l, SmoothRow r)
{
    uint8_t i,k,right_offset;
    Ports lo, hi;
    if(pwm_pending) return;
    i=(uint8_t)(pwm_front^SMOOTH_PHASES);
    lo=map_ports(l.lo,r.lo);
    if(l.lo==l.hi && r.lo==r.hi) {
        for(k=0;k<SMOOTH_PHASES;k++,i++) {
            pwm_a[i]=lo.a; pwm_b[i]=lo.b; pwm_c[i]=lo.c;
        }
        pwm_pending=1;
        return;
    }
    hi=map_ports(l.hi,r.hi);
    /* Move mono pairs and dots crossing LED 10/11 in the same PWM phase.
     * Keep the half-frame offset for independent row transitions. */
    right_offset=(mono && l.lo!=l.hi && r.lo!=r.hi) ? 0u : 2u;
    for(k=0;k<SMOOTH_PHASES;k++,i++) {
        uint8_t rk=(uint8_t)((k+right_offset)&(SMOOTH_PHASES-1u));
        pwm_a[i]=(rk<r.duty) ? hi.a : lo.a;
        pwm_b[i]=(k<l.duty) ? hi.b : lo.b;
        pwm_c[i]=(uint8_t)((((k<l.duty) ? hi.c : lo.c)&0xF0u)|
                           (((rk<r.duty) ? hi.c : lo.c)&0x0Fu));
    }
    pwm_pending=1;
}
#endif
static uint8_t ee_read(uint8_t addr)
{
    EEADRL=addr; EECON1=0; EECON1bits.RD=1;
    return EEDATL;
}
static void ee_write(uint8_t addr, uint8_t value)
{
#if SMOOTH_LED
    uint8_t gie;
#endif
    if(ee_read(addr)==value) return;
    EEADRL=addr; EEDATL=value; EECON1=0x04;
    /* Protect the EEPROM unlock; resume PWM during the write itself. */
#if SMOOTH_LED
    gie=INTCONbits.GIE;
#endif
    INTCONbits.GIE=0;
    EECON2=0x55; EECON2=0xAA; EECON1bits.WR=1;
#if SMOOTH_LED
    INTCONbits.GIE=gie;
#endif
    while(EECON1bits.WR) { }
    EECON1bits.WREN=0;
}
static void save(void)
{
    /* Keep v1.4 EEPROM IDs: skip old zero-based mode 7 (Peak Only).
     * This preserves saved Center Out Dot selections. */
    uint8_t stored_mode=(mode==RANDOM_MODE) ? 10u :
        (uint8_t)(mode>=7u ? mode+1u : mode);
    /* New scales occupy a separate byte-code range; old three scales
     * retain exactly the same EEPROM byte values. */
    if(scale>=SCALE_KA2281)
        ee_write(0, (uint8_t)(0xA0u + mode*2u + (scale-SCALE_KA2281)));
    else
        ee_write(0, (uint8_t)(0xC0u + stored_mode*3u + scale));
}
static void load(void)
{
    uint8_t v=ee_read(0);
    if(v>=0xA0u && v<0xA0u+MODE_COUNT*2u) {
        v-=0xA0u;
        mode=v/2u;
        scale=(uint8_t)(SCALE_KA2281+v%2u);
    } else if(v>=0xC0u && v<=0xE0u) {
        v-=0xC0u; mode=v/3u; scale=v%3u;
        if(mode==7u || mode==9u) mode=0u; /* removed modes -> Bar */
        else if(mode==8u) mode=7u; /* Center Out Dot */
        else if(mode==10u) mode=RANDOM_MODE; /* new Random ID */
    }
    else { mode=0; scale=0; }
}
/* 16-bit xorshift, nonzero state. Intended for visual effects, not crypto.
 * Rejection sampling removes modulo bias across the nonzero PRNG states.
 * Called only when starting Random or choosing a new effect/duration. */
static uint16_t random_next(void)
{
    uint16_t x=rng_state;
    x^=(uint16_t)(x<<7);
    x^=(uint16_t)(x>>9);
    x^=(uint16_t)(x<<8);
    rng_state=x;
    return x;
}
static uint8_t random_below(uint8_t bound)
{
    uint16_t x;
    uint16_t limit=(uint16_t)(65535u-(65535u%bound));
    do { x=(uint16_t)(random_next()-1u); } while(x>=limit);
    return (uint8_t)(x%bound);
}
static void shuffle_refill(uint8_t previous)
{
    uint8_t i,j,t;
    for(i=0;i<EFFECT_COUNT;i++) shuffle_order[i]=i;
    for(i=EFFECT_COUNT-1u;i>0u;i--) {
        j=random_below((uint8_t)(i+1u));
        t=shuffle_order[i]; shuffle_order[i]=shuffle_order[j]; shuffle_order[j]=t;
    }
    /* Prevent a repeated effect at the boundary of two shuffled rounds,
     * or when entering Random from the preceding manual effect. */
    if(shuffle_order[0]==previous) {
        j=(uint8_t)(1u+random_below(EFFECT_COUNT-1u));
        t=shuffle_order[0]; shuffle_order[0]=shuffle_order[j]; shuffle_order[j]=t;
    }
    shuffle_pos=0;
}
/* Coherent 16-bit read while Timer1 runs. */
static uint16_t random_timer_now(void)
{
    uint8_t hi, lo;
    do {
        hi=TMR1H;
        lo=TMR1L;
    } while(hi!=TMR1H);
    return (uint16_t)(((uint16_t)hi<<8)|lo);
}
/* Read the free-running Timer1 without resetting the Random clock.
 * Even remaining phase counts mean all LEDs on, odd counts mean off. */
static void flash_start(uint8_t pulses)
{
    flash_last=random_timer_now();
    flash_elapsed=0;
    flash_phases=(uint8_t)(2u*pulses);
}
static void flash_tick(void)
{
    uint16_t now=random_timer_now();
    flash_elapsed+=(uint16_t)(now-flash_last);
    flash_last=now;
    if(flash_elapsed>=FLASH_PHASE_TICKS) {
        flash_elapsed-=FLASH_PHASE_TICKS;
        flash_phases--;
    }
}
static void random_advance(void)
{
    uint8_t seconds;
    if(shuffle_pos>=EFFECT_COUNT) shuffle_refill(effect_mode);
    effect_mode=shuffle_order[shuffle_pos++];
    seconds=(uint8_t)(RANDOM_MIN_S+
        random_below(RANDOM_MAX_S-RANDOM_MIN_S+1u));
    random_remaining_ticks=(uint32_t)seconds*RANDOM_T1_HZ;
    random_t1_last=random_timer_now();
}
/* Called from the existing display loop; time comes from Timer1 hardware.
 * No Random-specific interrupt or delay. Read at least once per 131.072 ms.
 * Unsigned 16-bit subtraction handles one counter wrap between reads.
 * Preserve the meter/peak state and scale across automatic changes.
 * The ADC sample and elapsed button timing vary the initial PRNG state. */
static void random_tick(uint16_t sample)
{
    uint16_t now, elapsed;
    ++entropy_ticks;
    if(mode!=RANDOM_MODE) {
        effect_mode=mode;
        random_running=false;
        return;
    }
    if(!random_running) {
        rng_state^=entropy_ticks;
        rng_state^=(uint16_t)(sample<<5);
        if(!rng_state) rng_state=0xACE1u;
        random_running=true;
        shuffle_refill(effect_mode);
        random_advance();
        flash_start(3u);
        return;
    }
    now=random_timer_now();
    elapsed=(uint16_t)(now-random_t1_last);
    random_t1_last=now;
    if((uint32_t)elapsed>=random_remaining_ticks) random_advance();
    else random_remaining_ticks-=elapsed;
}
static uint16_t adc(uint8_t ch)
{
    ADCON0=(uint8_t)(1u | ((uint16_t)ch<<2));
    __delay_us(35);
    ADCON0 |= 0x02u;
    while(ADCON0 & 0x02u) { }
    return ((uint16_t)ADRESH<<8)|ADRESL;
}
static uint8_t led_count(void) { return mono ? 20u : 10u; }
#if SMOOTH_LED
/* Select on a scale or channel-count change, avoiding a multiply per lookup. */
static const uint16_t *active_threshold;
static void select_thresholds(void)
{
    active_threshold=mono ? mono_threshold[scale] : threshold[scale];
}
#endif
static uint16_t threshold_at(uint8_t i)
{
#if SMOOTH_LED
    return active_threshold[i];
#else
    return mono ? mono_threshold[scale][i] : threshold[scale][i];
#endif
}
static uint8_t level_of(uint16_t v)
{
    uint8_t n=0;
#if SMOOTH_LED
    uint8_t count=led_count();
    if(v<threshold_at(0)) return 0;
    n=1;
    if(v>=threshold_at(count-1u)) return count;
    /* Bound the search even when the input jumps across many thresholds. */
    count--;
    while(n<count) {
        uint8_t mid=(uint8_t)((n+count)>>1);
        if(v>=threshold_at(mid)) n=(uint8_t)(mid+1u);
        else count=mid;
    }
#else
    while(n<led_count() && v>=threshold_at(n)) n++;
#endif
    return n;
}
#if SMOOTH_LED
/* Exact quotients for the existing filter divisors. A general 16-bit
 * division four times per stereo tick takes too much of its PWM budget.
 * The rounded numerator is at most 32755. */
static uint16_t filter_divide(uint16_t n, uint8_t tau)
{
    uint16_t q;
    uint8_t rem;
    if(tau==8u) return n>>3;
    if(tau==20u) {
        n>>=2;
        q=(n>>1)+(n>>2);
        q+=q>>4;
        q+=q>>8;
        q>>=2;
        rem=(uint8_t)(n-(q+(q<<2)));
        return (uint16_t)(q+(rem>=5u));
    }
    if(tau==12u) n>>=2;
    else if(tau==6u) n>>=1;
    q=(n>>2)+(n>>4);
    q+=q>>4;
    q+=q>>8;
    rem=(uint8_t)(n-(q+(q<<1)));
    if(rem>=9u) return (uint16_t)(q+3u);
    if(rem>=6u) return (uint16_t)(q+2u);
    return (uint16_t)(q+(rem>=3u));
}
#endif
/* Asymmetric first-order envelope smoothing, called once per 1 ms tick.
 * Rounded-up steps avoid fixed-point sticking; all sums fit in uint16_t.
 * Short attack/release filter suppresses brief glitches; display
 * hold and decay below set the visible response independently.
 */
static uint16_t smooth(uint16_t old, uint16_t target, uint8_t attack, uint8_t release)
{
    uint16_t d;
    if(target>old) {
        d=(uint16_t)(target-old);
#if SMOOTH_LED
        return (uint16_t)(old+filter_divide((uint16_t)(d+attack-1u),attack));
#else
        return (uint16_t)(old+(d+attack-1u)/attack);
#endif
    }
    if(target<old) {
        d=(uint16_t)(old-target);
#if SMOOTH_LED
        return (uint16_t)(old-filter_divide((uint16_t)(d+release-1u),release));
#else
        return (uint16_t)(old-(d+release-1u)/release);
#endif
    }
    return old;
}
static uint8_t level_hysteresis(uint16_t v, uint8_t previous)
{
#if SMOOTH_LED
    uint8_t count=led_count();
    if(previous<count && v>=threshold_at(previous)) return level_of(v);
    v+=HYST_ADC;
    if(previous && v<threshold_at(previous-1u)) return level_of(v);
    return previous;
#else
    while(previous<led_count() && v>=threshold_at(previous)) previous++;
    while(previous && v+HYST_ADC<threshold_at(previous-1u)) previous--;
    return previous;
#endif
}
static void update(Meter *m, uint16_t raw, bool relevel)
{
    uint16_t target=(uint16_t)(raw<<5);
    uint16_t value;
    uint8_t n, p;
#if SMOOTH_LED
    if(m->fade_ticks) m->fade_ticks--;
#endif
    if(scale==SCALE_KA2281)
        m->envelope=smooth(m->envelope,target,KA2281_ATTACK_TAU,KA2281_RELEASE_TAU);
    else
        m->envelope=smooth(m->envelope,target,ATTACK_TAU_MS,RELEASE_TAU_MS);
    m->fast=smooth(m->fast,target,PEAK_ATTACK_TAU_MS,PEAK_RELEASE_TAU_MS);
    value=(uint16_t)((m->envelope+16u)>>5);
    n=level_hysteresis(value,m->level);
    p=level_of((uint16_t)((m->fast+16u)>>5));
    if(relevel) {
#if SMOOTH_LED
        m->fade_ticks=0;
#endif
        /* Discard held levels from the previous scale. */
        m->level=level_of(value);
        m->peak=p>m->level ? p : m->level;
        m->level_wait=(m->level && scale!=SCALE_KA2281) ? NORMAL_HOLD_MS : 0u;
        m->peak_wait=m->peak ? HOLD_MS : 0u;
        return;
    }
    /* New higher levels appear without a per-LED rise delay.
     * When the measured level falls, keep the displayed level briefly,
     * then step down one LED at a time until the measured level is met. */
#if SMOOTH_LED
    if(n>m->level || scale==SCALE_KA2281) m->fade_ticks=0;
#endif
    if(scale==SCALE_KA2281) {
        /* Follow the fast envelope in both directions, without the
         * artificial per-LED fall delay. Peak Hold remains independent. */
        m->level=n;
        m->level_wait=0;
    } else if(n>=m->level) {
        m->level=n;
        m->level_wait=n ? NORMAL_HOLD_MS : 0u;
    } else {
        if(m->level_wait) m->level_wait--;
        if(!m->level_wait) {
            m->level--;
            m->level_wait=mono ? MONO_NORMAL_FALL_MS : NORMAL_FALL_MS;
#if SMOOTH_LED
            m->fade_ticks=(uint8_t)m->level_wait;
#endif
        }
    }
    /* Independent peak marker: 500 ms hold, then 82 ms per LED.
     * Never let the marker drop below the visible level. */
    if(p>0u && p>=m->peak) {
        m->peak=p;
        m->peak_wait=HOLD_MS;
    } else if(m->peak>m->level) {
        if(m->peak_wait) m->peak_wait--;
        if(!m->peak_wait) {
            m->peak--;
            m->peak_wait=mono ? MONO_PEAK_FALL_MS : FALL_MS;
        }
    } else if(m->peak_wait) {
        m->peak_wait--;
    }
    if(m->peak<m->level) {
        m->peak=m->level;
        m->peak_wait=HOLD_MS;
    }
}
#if !SMOOTH_LED
static uint16_t bar(uint8_t n) { return (uint16_t)((1u<<n)-1u); }
static uint16_t dot(uint8_t n) { return n ? (uint16_t)(1u<<(n-1u)) : 0u; }
static uint16_t pattern(const Meter *m)
{
    uint8_t n=m->level, h=(uint8_t)((n+1u)/2u);
    switch(effect_mode) {
        case 0: return bar(n);
        case 1: return dot(n);
        case 2: case 3: {
            uint16_t marker=dot(m->peak);
            return marker | (effect_mode==2u ? bar(n) : dot(n));
        }
        case 4: return (uint16_t)(bar(2u*h)<<(5u-h));
        case 5: return (uint16_t)(bar(h)|(bar(h)<<(10u-h)));
        case 6: /* Outside In Dot: two LEDs move toward the center. */
            return h ? (uint16_t)(dot(h)|dot(11u-h)) : 0u;
        case 7: /* Center Out Dot: two LEDs move toward the ends. */
            return h ? (uint16_t)(dot(6u-h)|dot(5u+h)) : 0u;
        default: return 0;
    }
}
/* 20-bit patterns: use explicitly 32-bit shifts on PIC (int is 16-bit).
 * Same eight effects as stereo, around LED 10/11 for centered effects. */
static uint32_t mono_bar(uint8_t n) { return (UINT32_C(1)<<n)-UINT32_C(1); }
static uint32_t mono_dot(uint8_t n) { return n ? UINT32_C(1)<<(n-1u) : 0u; }
static uint32_t mono_pattern(const Meter *m)
{
    uint8_t n=m->level, h=(uint8_t)((n+1u)/2u);
    switch(effect_mode) {
        case 0: return mono_bar(n);
        case 1: return mono_dot(n);
        case 2: case 3: {
            uint32_t marker=mono_dot(m->peak);
            return marker | (effect_mode==2u ? mono_bar(n) : mono_dot(n));
        }
        case 4: return mono_bar(2u*h)<<(10u-h);
        case 5: return mono_bar(h)|(mono_bar(h)<<(20u-h));
        case 6: return h ? mono_dot(h)|mono_dot(21u-h) : 0u;
        case 7: return h ? mono_dot(11u-h)|mono_dot(10u+h) : 0u;
        default: return 0u;
    }
}
#else
/* Fixed masks avoid variable shifts on the PIC in the PWM display path. */
static const uint32_t dot_mask[21]={
    0x00000UL,0x00001UL,0x00002UL,0x00004UL,0x00008UL,0x00010UL,0x00020UL,
    0x00040UL,0x00080UL,0x00100UL,0x00200UL,0x00400UL,0x00800UL,0x01000UL,
    0x02000UL,0x04000UL,0x08000UL,0x10000UL,0x20000UL,0x40000UL,0x80000UL
};
static uint16_t bar(uint8_t n) { return n ? (uint16_t)((dot_mask[n]<<1)-1u) : 0u; }
static uint16_t dot(uint8_t n) { return (uint16_t)dot_mask[n]; }
static uint16_t pattern_at(uint8_t n)
{
    uint8_t h=(uint8_t)((n+1u)/2u);
    switch(effect_mode) {
        case 0: case 2: return bar(n);
        case 1: case 3: return dot(n);
        case 4: return (uint16_t)(bar(2u*h)<<(5u-h));
        case 5: return (uint16_t)(bar(h)|(bar(h)<<(10u-h)));
        case 6: /* Outside In Dot: two LEDs move toward the center. */
            return h ? (uint16_t)(dot(h)|dot(11u-h)) : 0u;
        case 7: /* Center Out Dot: two LEDs move toward the ends. */
            return h ? (uint16_t)(dot(6u-h)|dot(5u+h)) : 0u;
        default: return 0;
    }
}
/* 20-bit patterns: use explicitly 32-bit shifts on PIC (int is 16-bit).
 * Same eight effects as stereo, around LED 10/11 for centered effects. */
static uint32_t mono_bar(uint8_t n) { return n ? (dot_mask[n]<<1)-UINT32_C(1) : 0u; }
static uint32_t mono_dot(uint8_t n) { return dot_mask[n]; }
static uint32_t mono_pattern_at(uint8_t n)
{
    uint8_t h=(uint8_t)((n+1u)/2u);
    switch(effect_mode) {
        case 0: case 2: return mono_bar(n);
        case 1: case 3: return mono_dot(n);
        case 4: return mono_bar(2u*h)<<(10u-h);
        case 5: return mono_bar(h)|(mono_bar(h)<<(20u-h));
        case 6: return h ? mono_dot(h)|mono_dot(21u-h) : 0u;
        case 7: return h ? mono_dot(11u-h)|mono_dot(10u+h) : 0u;
        default: return 0u;
    }
}
/* 0..4 duty steps from a fraction; avoid division in the display loop.
 * Threshold differences in Q5 and their 4x products fit uint16_t. */
static uint8_t duty_fraction(uint16_t pos, uint16_t span)
{
    uint16_t x;
    if(!span || pos>=span) return SMOOTH_PHASES;
    x=(uint16_t)(pos<<2);
    if(x>=(span<<1)+span) return 3u;
    if(x>=(span<<1)) return 2u;
    return (x>=span) ? 1u : 0u;
}
typedef struct { uint8_t lower,upper,duty; } Blend;
static Blend blend(const Meter *m)
{
    Blend b;
    uint8_t n=m->level, count=led_count();
    uint16_t lo, hi, v=m->envelope;
    b.lower=n; b.upper=n; b.duty=0;
    if(effect_mode>=4u) {
        /* Center/Outside modes move in symmetric pairs. Their integer
         * patterns change at odd level numbers (1,3,5,...). Blend over
         * the whole interval between successive odd thresholds. */
        uint8_t pair=(uint8_t)((n+1u)/2u);
        if(pair>=count/2u) return b;
        b.lower=pair ? (uint8_t)(2u*pair-1u) : 0u;
        b.upper=(uint8_t)(2u*pair+1u);
    } else {
        if(n>=count) return b;
        b.upper=(uint8_t)(n+1u);
    }
    lo=b.lower ? (uint16_t)(threshold_at(b.lower-1u)<<5) : 0u;
    hi=(uint16_t)(threshold_at(b.upper-1u)<<5);
    if(!n && v<=(HYST_ADC<<5)) v=0;
    if(v>lo) b.duty=duty_fraction((uint16_t)(v-lo),(uint16_t)(hi-lo));
    /* Existing level hold is retained. During a controlled downward
     * step, crossfade from the just-removed pattern over its fall time. */
    if(m->fade_ticks && (effect_mode<4u || !(n&1u))) {
        uint8_t f=duty_fraction(m->fade_ticks,
                     mono ? MONO_NORMAL_FALL_MS : NORMAL_FALL_MS);
        if(f>b.duty) b.duty=f;
    }
    return b;
}
static SmoothRow smooth_row(const Meter *m)
{
    Blend b=blend(m);
    SmoothRow r;
    /* The held marker belongs to both PWM states, even at the live level. */
    uint16_t marker=(effect_mode==2u || effect_mode==3u) ? dot(m->peak) : 0u;
    r.lo=pattern_at(b.lower)|marker;
    r.hi=b.duty ? (uint16_t)(pattern_at(b.upper)|marker) : r.lo;
    r.duty=b.duty;
    return r;
}
static void smooth_mono(const Meter *m, SmoothRow *l, SmoothRow *r)
{
    Blend b=blend(m);
    uint32_t marker=(effect_mode==2u || effect_mode==3u) ? mono_dot(m->peak) : 0u;
    uint32_t lo=mono_pattern_at(b.lower)|marker;
    uint32_t hi=b.duty ? mono_pattern_at(b.upper)|marker : lo;
    l->lo=(uint16_t)(lo&0x03FFu); r->lo=(uint16_t)((lo>>10)&0x03FFu);
    l->hi=(uint16_t)(hi&0x03FFu); r->hi=(uint16_t)((hi>>10)&0x03FFu);
    l->duty=r->duty=b.duty;
}
#endif
static void clear_meters(void)
{
    left.level=left.peak=right.level=right.peak=0;
    left.envelope=left.fast=left.level_wait=left.peak_wait=0;
    right.envelope=right.fast=right.level_wait=right.peak_wait=0;
#if SMOOTH_LED
    left.fade_ticks=right.fade_ticks=0;
#endif
}
/* Called from the existing 1 ms loop. No delays or extra interrupts. */
static void jumper_tick(void)
{
    bool requested_mono;
    if(++jumper_div < JUMPER_POLL_MS) return;
    jumper_div=0;
    requested_mono=(PORTB & 0x40u)==0;
    if(requested_mono==mono) {
        jumper_count=0;
        return;
    }
    if(++jumper_count >= JUMPER_CONFIRM_SAMPLES) {
        jumper_count=0;
        mono=requested_mono;
#if SMOOTH_LED
        select_thresholds();
#endif
        /* Never carry a 20-LED level into the 10-LED pattern code. */
        clear_meters();
        /* Display mode, scale, button state and EEPROM are unchanged. */
    }
}
static void short_press(void)
{
    flash_phases=0; /* Show the new selection immediately. */
    if(scale_menu) {
        scale=(uint8_t)((scale+1u)%SCALE_COUNT);
#if SMOOTH_LED
        select_thresholds();
#endif
        refresh_levels=true; /* Recalculate immediately in the new scale. */
    } else {
        mode=(uint8_t)((mode+1u)%MODE_COUNT);
    }
    /* One EEPROM byte, written only for a debounced manual change.
     * No five-second vulnerability to power loss. The actual EEPROM
     * write must finish before power is removed. */
    save();
    idle=0;
}
static void long_press(void)
{
    idle=0; /* Manual changes are already stored. */
    scale_menu=!scale_menu;
    if(scale_menu) flash_start(2u);
    else flash_phases=0;
}
static void button_tick(void)
{
    bool raw=(PORTB & 0x80u)==0;
    if(raw!=stable_pressed) {
        if(++debounce>=DEBOUNCE_MS) {
            debounce=0; stable_pressed=raw;
            if(raw) { pressed_ms=0; long_done=false; idle=0; }
            else {
                if(!long_done) short_press();
                idle=0;
            }
        }
    } else debounce=0;
    if(stable_pressed) {
        idle=0;
        if(!long_done && raw && ++pressed_ms>=LONG_MS) {
            long_done=true;
            long_press();
        }
    } else if(!raw && scale_menu) {
        if(++idle>=MENU_MS) {
            idle=0;
            scale_menu=false;
            flash_phases=0;
        }
    }
}
static void init(void)
{
    INTCON=0;
    OSCCON=0x7A; /* IRCF=1111: 16 MHz; SCS=10 internal */
    LATA=0; LATB=0; LATC=0;
    ANSELA=0x03; ANSELB=0;
    CM1CON0=0; CM2CON0=0; LCDCON=0; DACCON0=0; FVRCON=0;
    TRISA=0x03; TRISB=0xC0; TRISC=0;
    /* External 10k pull-up is required on RB6, jumper to GND for mono.
     * Allow supply and input to settle before reading the initial mode. */
    __delay_ms(20);
    mono=(PORTB & 0x40u)==0;
    jumper_div=jumper_count=0;
    ADCON1=0xA0; /* right justified, Fosc/32, VDD/VSS reference */
    ADCON0=1;
    load(); clear_meters();
#if SMOOTH_LED
    select_thresholds();
#endif
    effect_mode=(mode==RANDOM_MODE) ? EFFECT_COUNT : mode;
    /* At boot, mix several ADC low bits into the nonzero PRNG state.
     * A silent, identical startup can still produce the same sequence. */
    if(mode==RANDOM_MODE) {
        uint8_t i;
        for(i=0;i<8u;i++) {
            rng_state^=adc(0);
            if(!rng_state) rng_state=0xACE1u;
            (void)random_next();
        }
    }
    /* Timer1: Fosc/4 / 8 = 500 kHz, internal clock, gate off.
     * Free-running, no interrupt, no external pin or crystal. */
    T1CON=0; T1GCON=0; TMR1H=0; TMR1L=0;
    PIR1bits.TMR1IF=0; T1CON=0x31;
    /* Timer2: Fosc/4 / 16 / 250 = 1000 Hz. Poll flag, no ISR. */
    T2CON=0; TMR2=0; PR2=249; PIR1bits.TMR2IF=0; T2CON=0x06;
#if SMOOTH_LED
    /* Timer0 internal Fosc/4, no prescaler: overflow every 64 us.
     * Four phases = 256 us, nominal 3906.25 Hz PWM. No timer reload. */
    OPTION_REG=(uint8_t)((OPTION_REG&0xDFu)|0x08u);
    TMR0=0; INTCONbits.TMR0IF=0;
    INTCONbits.TMR0IE=1; INTCONbits.GIE=1;
#endif
}
void main(void)
{
    init();
    for(;;) {
        while(!PIR1bits.TMR2IF) { }
        PIR1bits.TMR2IF=0;
        jumper_tick();
        button_tick();
        /* ADC and display continue to run even while changing settings. */
        {
            uint16_t l=adc(0);
            uint16_t lp,rp;
#if SMOOTH_LED
            SmoothRow sl,sr;
#endif
            random_tick(l);
            if(mono) {
#if !SMOOTH_LED
                uint32_t mask;
#endif
                update(&left,l,refresh_levels);
#if SMOOTH_LED
                smooth_mono(&left,&sl,&sr);
#else
                mask=mono_pattern(&left);
                lp=(uint16_t)(mask & 0x03FFu);
                rp=(uint16_t)((mask>>10) & 0x03FFu);
#endif
            } else {
                uint16_t r=adc(1);
                update(&left,l,refresh_levels);
                update(&right,r,refresh_levels);
#if SYNC_EFFECTS
                if(effect_mode>=4u && effect_mode<EFFECT_COUNT) {
                    /* A shared maximum makes both decorative rows move together.
                     * All other modes retain independent stereo. */
#if SMOOTH_LED
                    /* Select the larger interpolated level if integer
                     * levels tie, rather than always selecting left. */
                    sl=smooth_row((left.level>right.level ||
                        (left.level==right.level && left.envelope>=right.envelope))
                        ? &left : &right);
                    /* Separate stores avoid XC8's bad chained struct copy. */
                    sr=sl;
#else
                    lp=rp=pattern(left.level>=right.level ? &left : &right);
#endif
                } else
#endif
                {
#if SMOOTH_LED
                    sl=smooth_row(&left);
                    sr=smooth_row(&right);
#else
                    lp=pattern(&left);
                    rp=pattern(&right);
#endif
                }
            }
            refresh_levels=false;
#if SMOOTH_LED
            lp=sl.lo; rp=sr.lo;
#endif
            /* Override both PWM states while metering and controls continue. */
            if(flash_phases) {
                flash_tick();
                if(flash_phases) {
                    lp=(flash_phases&1u) ? 0u : ALL_LEDS;
                    rp=lp;
#if SMOOTH_LED
                    sl.hi=lp;
                    sr.hi=rp;
#endif
                }
            }
#if SMOOTH_LED
            sl.lo=lp; sr.lo=rp;
            pwm_submit(sl,sr);
#else
            leds(lp,rp);
#endif
        }
    }
}
