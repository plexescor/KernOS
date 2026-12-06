#include "TTY/TTY.hpp"
#include "limine.h"
#include "Fonts/PSFfonts.hpp"
#include "Framebuffer/Framebuffer.hpp"
#include "Libc/Memory.hpp"
#include <cstdint>
#include <cstddef>

#include "Kernel/Prelude.hpp"

#include "Type/KString.hpp"

extern char _binary_Fonts_Font_psf_start[];
extern char _binary_Fonts_Font_psf_end[];
extern char _binary_Fonts_Font_psf_size[];

#define PIXEL uint32_t

static uint8_t* backBuffer;
static uint64_t backBufferSize;

void TTY::init()
{
    struct limine_framebuffer* fb = Framebuffer::getFramebuffer(0);
	uint64_t pitch = Framebuffer::getFramebufferPitch(fb);
    backBufferSize = pitch * fb->height;
    Result<void*> allocationResult = Libc::Memory::kmalloc(backBufferSize);
    if (!allocationResult && allocationResult.error() == Error::OUT_OF_MEMORY)
    {
        kpanic("OOM in KString construction!");
    }
    else if (!allocationResult)
    {
        kpanic("Unknown error in KString construction!");
    }
    backBuffer = reinterpret_cast<uint8_t*>(allocationResult.value()); 
    Libc::Memory::kmemset(backBuffer, 0, backBufferSize);
    Libc::Memory::kmemcpy64(backBuffer, fb->address, backBufferSize);
}

void TTY::putChar(uint16_t c, size_t cX, size_t cY, TTY::Color foregroundColor, TTY::Color backgroundColor)
{
    PSF_font *font = (PSF_font*)&_binary_Fonts_Font_psf_start;

    uint8_t* glyph =
        (uint8_t*)&_binary_Fonts_Font_psf_start +
        font->headersize +
        (c>0&&c<font->numglyph?c:0)*font->bytesperglyph;
    /* calculate the upper left corner on screen where we want to display.
       we only do this once, and adjust the offset later. This is faster. */

	// Hardcode the index for now
	struct limine_framebuffer* fb = Framebuffer::getFramebuffer(0);
	uint64_t pitch = Framebuffer::getFramebufferPitch(fb);
	uint8_t* base = (uint8_t*)fb->address;
    int offsets =
        (cY * font->height * pitch) +
        (cX * (font->width + 1) * sizeof(PIXEL));

	uint32_t bytesPerGlyphLine = (font->width + 7) / 8;

	uint32_t x, y, line;
    for(y = 0; y < font->height; y++){
        /* save the starting position of the line */
        line = offsets;
        /* Calulate where the first byte for this line of the glyph is. */
        uint8_t* currentByte = glyph + (bytesPerGlyphLine * y);
        /* Start with a mask at this byte's MSB */
        uint8_t mask = 1<< 7;
        /* display a row */
        for(x = 0; x <font->width; x++)
		{
            *((PIXEL*)(base + line)) = (*currentByte & mask) ? static_cast<uint32_t>(foregroundColor)
                                                            : static_cast<uint32_t>(backgroundColor);
            
            if (backBuffer)
                *((PIXEL*)(backBuffer + line)) = (*currentByte & mask) ? static_cast<uint32_t>(foregroundColor)
                                                                : static_cast<uint32_t>(backgroundColor);
            mask >>= 1;
            if (mask == 0){
                /* We have read this byte of the glyph.
                Reset mask and move to next byte */
                mask = 1<<7;
                currentByte += 1;
            }
            /* adjust to the next pixel in framebuffer */
            line += sizeof(PIXEL);
        }
        /* adjust to the next line in framebuffer */
        offsets  += pitch;
    }
}

// why we init it to -1? because otherwise the output starts from line 2nd (1st line is empty)
// in simple words, "\n" must be the first thing that MUST be printed no matter what
static uint64_t y = -1; 

static uint64_t x = 0;

void TTY::putString(const KString& str,  TTY::Color foregroundColor, TTY::Color backgroundColor)
{
    TTY::putString(str.toCString(), foregroundColor, backgroundColor);
}

// Overload
void TTY::putString(const KString& str,  TTY::Color foregroundColor)
{
    TTY::putString(str.toCString(), foregroundColor, TTY::Color::BLACK);
}

void TTY::putString(const char* str, TTY::Color foregroundColor, TTY::Color backgroundColor)
{
    PSF_font *font = (PSF_font*)&_binary_Fonts_Font_psf_start;
    struct limine_framebuffer* fb = Framebuffer::getFramebuffer(0);
    
    while (*str)
    {
        if (*str == '\n')
        {
            y++;          // move down one character row
            x = 0;  // reset to left margin
            if (y >= (fb->height / font->height))
            {
                scrollLine(font->height, TTY::Color::BLACK);
                y = (fb->height / font->height) - 1;
            }
        }
        else
        {
            TTY::putChar((uint16_t)*str, x, y, foregroundColor, backgroundColor);
            x++;
        }
        str++;
    }
}

void TTY::putString(const char* str, TTY::Color foregroundColor)
{
    TTY::putString(str, foregroundColor, TTY::Color::BLACK);
}

void TTY::scrollLine(uint64_t pixels, TTY::Color backgroundColor)
{
    if (!backBuffer) return;
    struct limine_framebuffer* fb = Framebuffer::getFramebuffer(0);
	uint64_t pitch = Framebuffer::getFramebufferPitch(fb);

    if (pixels == 0 || pixels >= fb->height) return;

    size_t moveBytes = (fb->height - pixels) * pitch;
    Libc::Memory::kmemmove(backBuffer, backBuffer + (pixels * pitch), moveBytes);

    for (size_t y = fb->height - pixels; y < fb->height; y++) 
    {
        uint32_t* row = (uint32_t *)(backBuffer + (y * pitch));
        for (size_t x = 0; x < fb->width; x++) 
        {
            row[x] = static_cast<uint32_t>(backgroundColor);
        }
    }

    Libc::Memory::kmemcpy64(fb->address, (void*)backBuffer, backBufferSize);
}