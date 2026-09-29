#include "../../decoder_modules/radio/src/rds.h"

#include <cassert>
#include <cstdio>
#include <string>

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

    std::puts("PASS: RDS text in EBU Latin to UTF-8, trimming, reset");
    return 0;
}
