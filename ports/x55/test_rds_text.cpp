#include "../../decoder_modules/radio/src/rds.h"

#include <cassert>
#include <cstdio>
#include <string>

// Feeds one group (blocks A, B, C, D) as the demodulator would: 16 data bits
// and a 10 bit checkword whose syndrome identifies the block.
static uint16_t syndrome(uint32_t block) {
    uint16_t syn = 0;
    for (int i = 25; i >= 0; i--) {
        uint8_t out = (syn >> 9) & 1;
        syn = (syn << 1) & 0x3FF;
        syn ^= 0b0110111001 * out;
        syn ^= 0b1100011011 * ((block >> i) & 1);
    }
    return syn;
}

static void feedBlock(rds::RDSDecoder& decoder, uint16_t data, uint16_t wanted) {
    uint32_t block = 0;
    for (uint32_t check = 0; check < 1024; check++) {
        block = ((uint32_t)data << 10) | check;
        if (syndrome(block) == wanted) { break; }
    }
    assert(syndrome(block) == wanted);
    uint8_t bits[26];
    for (int i = 0; i < 26; i++) { bits[i] = (block >> (25 - i)) & 1; }
    decoder.process(bits, 26);
}

static void feedGroup(rds::RDSDecoder& decoder, uint16_t pi) {
    feedBlock(decoder, pi, 0b1111011000);
    feedBlock(decoder, 5 << 5, 0b1111010100);  // group 0A, PTY 5
    feedBlock(decoder, 0xE0E0, 0b1001011100);
    feedBlock(decoder, 0x4142, 0b1001011000);
}

int main() {
    using rds::RDSDecoder;
    // Names are padded to 8 characters; the handheld shows them trimmed.
    assert(RDSDecoder::toUtf8("RADIO   ") == "RADIO");
    assert(RDSDecoder::toUtf8("        ").empty());
    // EBU Latin: the Portuguese letters Brazilian stations send.
    assert(RDSDecoder::toUtf8("Cora\x9B\xF0o") == "Coração");
    assert(RDSDecoder::toUtf8("\x80gua \x8B \xC7") == "água Ç Ò");
    assert(RDSDecoder::toUtf8("M\x88sica \x92 \x96") == "Música ê ô");
    assert(RDSDecoder::toUtf8("\xC0 \xE6 \xF6") == "Á Õ õ");
    // Radiotext ends at a carriage return; control codes become spaces.
    assert(RDSDecoder::toUtf8("Now playing\rgarbage") == "Now playing");
    assert(RDSDecoder::toUtf8("A\x0B" "B") == "A B");
    // Letters without a Latin-1 form.
    assert(RDSDecoder::toUtf8("\x8C") == "?");

    // A fresh decoder has no name yet, and a reset forgets it.
    RDSDecoder decoder;
    assert(!decoder.PSNameComplete());
    decoder.reset();
    assert(!decoder.PSNameValid() && !decoder.radioTextValid());

    // A lone group, or changing codes as noise gives, never reports a PI.
    RDSDecoder noisy;
    const uint16_t codes[] = { 0xBF5D, 0x0526, 0x20C9, 0x6F6E, 0x9455, 0xA074 };
    for (uint16_t code : codes) {
        feedGroup(noisy, code);
        assert(!noisy.piConfirmed());
    }

    // Three groups in a row confirm it; one odd group does not replace it.
    RDSDecoder station;
    for (int i = 0; i < 5; i++) { feedGroup(station, 0xB123); }
    assert(station.piConfirmed() && station.getPI() == 0xB123);
    assert((int)station.getConfirmedProgramType() == 5);
    feedGroup(station, 0x1111);
    assert(station.getPI() == 0xB123);
    station.reset();
    assert(!station.piConfirmed());

    // DSP-07: co-channel. PI and texts shown are always of the same station.
    RDSDecoder mixed;
    auto name = [](RDSDecoder& decoder, uint16_t pi, char letter, int segment) {
        uint16_t pair = (uint16_t)((letter << 8) | letter);
        feedBlock(decoder, pi, 0b1111011000);
        feedBlock(decoder, (uint16_t)((5 << 5) | segment), 0b1111010100);
        feedBlock(decoder, 0xE0E0, 0b1001011100);
        feedBlock(decoder, pair, 0b1001011000);
    };
    auto consistent = [&]() {
        RDSDecoder::Snapshot s = mixed.snapshot();
        if (s.pi == 0xAAAA) { assert(s.name.empty() || s.name == "AAAAAAAA"); }
        else if (s.pi == 0xBBBB) { assert(s.name.empty() || s.name == "BBBBBBBB"); }
        else { assert(s.pi == -1 && s.name.empty()); }
    };
    for (int i = 0; i < 8; ++i) { name(mixed, 0xAAAA, 'A', i % 4); consistent(); }
    assert(mixed.snapshot().name == "AAAAAAAA");
    // Alternating: the other station never takes over, nor leaks into the name.
    for (int i = 0; i < 24; ++i) {
        name(mixed, (i & 1) ? 0xAAAA : 0xBBBB, (i & 1) ? 'A' : 'B', (i / 2 + 3) % 4);
        consistent();
    }
    assert(mixed.snapshot().pi == 0xAAAA && mixed.snapshot().name == "AAAAAAAA");
    // It takes over after three groups in a row, with only its own letters.
    for (int i = 0; i < 8; ++i) { name(mixed, 0xBBBB, 'B', (i * 3) % 4); consistent(); }
    assert(mixed.snapshot().pi == 0xBBBB && mixed.snapshot().name == "BBBBBBBB");

    std::puts("PASS: RDS text in EBU Latin to UTF-8, trimming, reset");
    return 0;
}
