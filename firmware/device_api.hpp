#pragma once
#include <opxy/types.hpp>
extern "C" {
void mt_gui_update() __asm__("mt_gui_update");
void mt_stock_stopped() __asm__("mt_stock_stopped");
void mt_before_stock_key(const opxy::u32*) __asm__("mt_before_stock_key");
void mt_stock_note_input() __asm__("mt_stock_note_input");
void mt_after_stock_key(opxy::u32) __asm__("mt_after_stock_key");
void mt_audio_clock() __asm__("mt_audio_clock");
}
