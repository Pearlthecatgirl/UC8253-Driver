#include <stdint.h>
#include <Arduino.h>
#include <SPI.h>
#include <stdarg.h>

#include "fonts.hpp"

#define WHITE 1
#define BLACK 0

#define UP 		1
#define DOWN 	2
#define LEFT	3
#define RIGHT 	4

/* Basic operation flow
 *
 * assume serial is setup
 * begin()
 * # methods to edit the fb
 *
 * # set refresh method
 * 	- fast full
 * 	- full
 * 	- partial
 *
 * # sendfb -> This method will send fb and refresh all at once
 *
 * end()
 *
 *
 * */

#define SPI_MAX_W_SPEED 20000000
#define SPI_DATA_ORDER	MSBFIRST
#define SPI_DATAMODE	SPI_MODE0

#define SMALLEST_PX_FONT_SIZE 8

#define WAIT_FAILURE(WAITER, WAITMAX)  \
	do { \
			while (!waitBusy()) { \
				if (rst_counter>WAITMAX) { \
					Serial.printf("%s wait exceeded %d times. Failing", WAITER, WAITMAX); \
					return false; \
				}  \
				Serial.printf("%s wait exceeded, retrying: tried %d times.", WAITER, rst_counter); \
				rst_counter++; \
			} \
			rst_counter=0; \
	}while(0)

#ifndef ASSERT
#define ASSERT(predicate, file) _impl_CASSERT_LINE(predicate,__LINE__,file)
#define _impl_PASTE(a,b) a##b
#define _impl_CASSERT_LINE(predicate, line, file) \
	typedef char _impl_PASTE(assertion_failed_##file##_,line)[2*!!(predicate)-1]
#endif


typedef enum {FULL, FULLFAST, PARTIAL, FASTPARTIAL} UC8253_refreshType;

class UC8253 {
	public:
		UC8253(const uint8_t scl, const uint8_t sda, const uint8_t res, const uint8_t dc, const uint8_t cs, const uint8_t busy, const uint32_t width, const uint32_t height):
			scl(scl), sda(sda), res(res), dc(dc), cs(cs), busy(busy), width(width), height(height) {
				fbsiz=height*(width/8); /* width is div by 8 because monochrome screen, consider bits instead */
				max_string_size=height*width/(SMALLEST_PX_FONT_SIZE*SMALLEST_PX_FONT_SIZE);
				fb=(uint8_t *)malloc(sizeof(uint8_t)*fbsiz);
				oldfb=(uint8_t *)malloc(sizeof(uint8_t)*fbsiz);
				memset(oldfb, 0xff, sizeof(uint8_t)*fbsiz);
				memset(fb, 0xff, sizeof(uint8_t)*fbsiz);
				this->rst_counter=0;
				this->refMode=FULL;
				this->upside_down=0;
				this->rotated=0;
				this->oldrotated=0;
				this->printc_cx=0;
				this->printc_cy=0;
			}
		bool begin(SPIClass *spi=new SPIClass(HSPI)) {
			pinMode(cs, OUTPUT);
			pinMode(dc, OUTPUT);
			pinMode(res, OUTPUT);
			pinMode(busy, INPUT);

			this->scrSPI=spi;
			scrSPI->begin(scl, -1, sda, cs); /* No miso line, data should be sent back via SDA? fake spi and all */
			scrSPI->beginTransaction(SPISettings(SPI_MAX_W_SPEED, SPI_DATA_ORDER, SPI_DATAMODE));
			return this->init();
		}
		bool end(void) {
			command(0x02);

			WAIT_FAILURE("sleeping", 5);

			command(0x07);
			data(0xa5);

			scrSPI->endTransaction();
			scrSPI->end();

			return true;
		}
		void setrefreshMode(const UC8253_refreshType ref) {
			this->refMode=ref;
		}
		void setRotated(uint8_t bool_value) {
			this->rotated=!!bool_value;
		}
		void setRAMStartStop(const uint16_t sx, const uint16_t sy, const uint16_t ex, const uint16_t ey) {
			ASSERT(sx > 0 && sy > 0, RAM_START_STOP_OUTOFBOUNDS);
			ASSERT(ex > 0 && ey > 0, RAM_START_STOP_OUTOFBOUNDS);
			ASSERT(sx < width && sy < height, RAM_START_STOP_OUTOFBOUNDS); /* x is 5 bits, y is 9 bits*/
			ASSERT(ex < width && ey < height, RAM_START_STOP_OUTOFBOUNDS);
			ASSERT(sx < ex, RAM_START_STOP_OUTOFBOUNDS); /* ignore all 0 widths/ 0 heights */
			ASSERT(sy < ey, RAM_START_STOP_OUTOFBOUNDS);

			command(0x90);
			data(((sx-1)&0xf8)|0x7); /*just take the upper 5 bits, bottom 3 bits are always 1*/
			data(((ex-1)&0xf8)|0x7); /*just take the upper 5 bits, bottom 3 bits are always 1*/
			data((sy-1)>>8);
			data((sy-1)&0xff);
			data((ey-1)>>8);
			data((ey-1)&0xff);
			data(0x00);
		}
		void pixel(const uint16_t x, const uint16_t y, const uint8_t bool_value) {
			uint8_t tmpbuf=flip_byte(fb[y*(width>>3)+(x>>3)]);
			tmpbuf=(tmpbuf&~(1<<(x%8)))|((!!bool_value)<<(x%8));
			fb[y*(width>>3)+(x>>3)]=flip_byte(tmpbuf);
		}
		bool sendfb(void) {
			uint8_t *tmpptr;
			/* Set partial refresh data */
			//setRAMStartStop(1, 1, width-1, height-1); /* 1 indexed. */
			setRAMStartStop(1, 1, width, height); /* 1 indexed. */
			command(0x91); /*PTIN*/

			command(0x10);
			uint32_t i;
			/*uhhh... TODO*/
			if (!oldrotated) {
				for (i=0;i<fbsiz;i++) data(oldfb[i]);
			} else {

			}

			command(0x13);
			if (!rotated) {
				for (i=0;i<fbsiz;i++) data(fb[i]);
			} else {

			}

			/* Refresh sequence */
			switch (refMode) {
				case FULL:
					command(0xE5);
					data(0x00); /* Default setting? test this*/

					command(0x50);
					data(0x97); /* FULL*/
					break;
				case FULLFAST:
					command(0xE0); /* Cascade setting */
					data(0x02);

					command(0xE5);
					data(0x5A); /* FAST */

					command(0x50);
					data(0x97); /* FULL */
					break;
				case PARTIAL:
					/*TODO this doesn't seem right, but lets roll with it for now*/
					command(0xE5);
					data(0x00); /* Default setting? test this*/

					command(0x50);
					data(0xD7); /* PARTIAL */
					break;
				case FASTPARTIAL:
					command(0xE0); /* Cascade setting */
					data(0x02);

					command(0xE5);
					data(0x6E); /* Default setting? test this*/

					command(0xE5); /* temperature sensing?? */
					data(0x6E);

					command(0x50);
					data(0xD7); /* PARTIAL */
					break;
				default:
					/*THIS SHOULD NOT HAPPEN*/
					break;
			}
			//command(0x50);
			//data(0x97);

			command(0x12);/* refresh */

			WAIT_FAILURE("refresh", 5);

			command(0x92); /*exit partial refresh mode*/

			oldrotated=rotated;
			tmpptr=oldfb;
			oldfb=fb;
			fb=tmpptr;

			return true;
		}
		void setfb(const uint8_t value) {
			size_t i;
			memset(fb, value, fbsiz);
			//for (i=0;i<fbsiz;i++) {
			//	this->fb[i]=value;
			//}
		}
		void setfb(const uint8_t value, const size_t size, const size_t start) {
			ASSERT(start<size, size_must_be_greater_than_start);
			ASSERT(start+size<fbsiz, newsize_greater_than_bufsiz);
			size_t i;
			memset(fb+start, value, size);
			//for (i=start;i<size;i++) {
			//	this->fb[i]=value;
			//}
		}
		void drawChar(const uint16_t x, const uint16_t y, uint8_t bool_value, const char c) {
			bitmap(x, y, 1, 8, !!bool_value, FONT_SEL(pearlbasic_8x8, c));
		}
		void rect(const uint16_t x, const uint16_t y, const uint16_t w, const uint16_t h, uint8_t bool_value, uint8_t fill=true) {
			/* If the first byte is not the last byte
			 * then there exist bytes which we can just
			 * fill
			 * */

			uint16_t byte_x=((x>>3)+1), byte_x_end=((x+w)>>3), sy, sx;
			if (fill) {
				uint8_t head=(8-(((x>>3)+1)<<3)+x), tail=(x+w-(((((x+w)>>3)+1)<<3)));
				if (!!bool_value==BLACK) {
					for (sy=y;sy<=(y+h);sy++) {
						memset(fb+(sy*(width>>3)+(byte_x-1)), ~(0xff>>head), sizeof(char));
						memset(fb+(sy*(width>>3)+(byte_x_end)), (0xff>>tail<<tail), sizeof(char));
						memset(fb+(sy*(width>>3)+(byte_x)), bool_value*0xff, (size_t)(byte_x_end-byte_x));
					}
				} else {
					for (sy=y;sy<=(y+h);sy++) {
						memset(fb+(sy*(width>>3)+(byte_x-1)), (0xff>>head), sizeof(char));
						memset(fb+(sy*(width>>3)+(byte_x_end)), ~(0xff>>tail<<tail), sizeof(char));
						memset(fb+(sy*(width>>3)+(byte_x)), bool_value*0xff, (size_t)(byte_x_end-byte_x));
					}
				}
				/*	(((x>>3)+1)<<3)-x  : -> number of pixels in the start
				 *	0xff>>(8 - n) for n pixels
				 *	x+w - ((((x+w)>>3)<<3)) : -> number of pixels in the end
				 * */
			} else {
				memset(fb+(y*(width>>3)+(byte_x)), bool_value*0xff, (size_t)(byte_x_end-byte_x));
				memset(fb+((y+h)*(width>>3)+(byte_x)), bool_value*0xff, (size_t)(byte_x_end-byte_x));
				for (sy=y+1;sy<(y+h);sy++) {
					pixel(x, sy, bool_value);
					pixel(x+w, sy, bool_value);
				}
				for (sx=x;sx<((x>>3)+1)<<3;sx++) {
					pixel(sx, y, bool_value);
					pixel(sx, sy, bool_value);
				}
				for (sx=(((x+w)>>3)<<3);sx<=(x+w);sx++) {
					pixel(sx, y, bool_value);
					pixel(sx, sy, bool_value);
				}
			}
		}
		void setUpsideDown(uint8_t bool_value) {
			this->upside_down=!!bool_value;
			this->panelSetting();
		}
		void nprintf(const uint16_t n, const uint16_t x, const uint16_t y, const uint8_t bool_value, const char *fmt, ...) {
			char pstring[this->max_string_size];
			va_list args;
			char c;
			uint16_t cx=x, cy=y, i;

			va_start(args, fmt);
			vsprintf(pstring, fmt, args);
			va_end(args);

			while ((c=*(pstring+i++))!=0) {
				if (cx>=width) {
					cx=0;
					cy+=8;
				}
				if (cy>=height) return; /* Ignore all else */
				if (i>=n) return;

				if ((uint8_t)c<(uint8_t)' ') {
					switch ((uint8_t)c) {
						case (uint8_t)'\0':
							return;
						case (uint8_t)'\n':
							cy+=8;
							cx=0;
							break;
						case (uint8_t)'\t':
							cx+=16;
							break;
						case (uint8_t)'\r':
							cx=0;
							break;
						default: break;
					}
				} else if ((uint8_t)c<=(uint8_t)'~') {
					drawChar(cx, cy, !!bool_value, c);
					cx+=8;
				} else continue; /* ignore everything else for now */
			}
			/* Bad behaviour, but whatever, im lazy */
			if (!printc_locked) {
				this->printc_cx=cx;
				this->printc_cy=cy;
			}
		}
		void printf(const uint16_t x, const uint16_t y, const uint8_t bool_value, const char *fmt, ...) {
			char pstring[this->max_string_size];
			va_list args;
			char c;
			uint16_t cx=x, cy=y, i=0;

			va_start(args, fmt);
			vsprintf(pstring, fmt, args);
			va_end(args);

			while ((c=*(pstring+i++))!=0) {
				if (cx>=width) {
					cx=0;
					cy+=8;
				}
				if (cy>=height) return; /* Ignore all else */

				if ((uint8_t)c<(uint8_t)' ') {
					switch ((uint8_t)c) {
						case (uint8_t)'\0':
							return;
						case (uint8_t)'\n':
							cy+=8;
							cx=0;
							break;
						case (uint8_t)'\t':
							cx+=16;
							break;
						case (uint8_t)'\r':
							cx=0;
							break;
						default: break;
					}
				} else if ((uint8_t)c<=(uint8_t)'~') {
					drawChar(cx, cy, !!bool_value, c);
					cx+=8;
				} else continue; /* ignore everything else for now */
			}
			/* Bad behaviour, but whatever, im lazy */
			if (!printc_locked) {
				this->printc_cx=cx;
				this->printc_cy=cy;
			}
		}
		void printf(const uint16_t x, const uint16_t y, const uint8_t bool_value, const char *fmt, va_list va_args) {
			char pstring[this->max_string_size];
			char c;
			uint16_t cx=x, cy=y, i=0;
			va_list args;

			va_copy(args, va_args);
			vsprintf(pstring, fmt, args);

			while ((c=*(pstring+i++))!=0) {
				if (cx>=width) {
					cx=0;
					cy+=8;
				}
				if (cy>=height) return; /* Ignore all else */

				if ((uint8_t)c<(uint8_t)' ') {
					switch ((uint8_t)c) {
						case (uint8_t)'\0':
							return;
						case (uint8_t)'\n':
							cy+=8;
							cx=0;
							break;
						case (uint8_t)'\t':
							cx+=16;
							break;
						case (uint8_t)'\r':
							cx=0;
							break;
						default: break;
					}
				} else if ((uint8_t)c<=(uint8_t)'~') {
					drawChar(cx, cy, !!bool_value, c);
					cx+=8;
				} else continue; /* ignore everything else for now */
			}
			/* Bad behaviour, but whatever, im lazy */
			if (!printc_locked) {
				this->printc_cx=cx;
				this->printc_cy=cy;
			}
		}
		void line(const uint16_t sx, const uint16_t sy, const uint16_t ex, const uint16_t ey, const uint8_t bool_value) {
			uint16_t dx=ex-sx, dy=ey-sy;
			if (abs(dx)>abs(dy)) line_h(sx, sy, ex, ey, bool_value, dx, dy);
			else line_v(sx, sy, ex, ey, bool_value, dx, dy);
		}
		void print_c(const uint16_t x, const uint16_t y, const uint8_t bool_value, char *fmt, ...) {
			printc_cx=x;
			printc_cy=y;
			printc_locked=1;
			va_list args;
			va_start(args, fmt);
			printf(x, y, !!bool_value, fmt, args);
			va_end(args);
			printc_locked=0;
		}
		void print_c(const uint8_t bool_value, char *fmt, ...) {
			printc_locked=1;
			va_list args;
			va_start(args, fmt);
			printf(printc_cx, printc_cy, !!bool_value, fmt, args);
			va_end(args);
			printc_locked=0;
		}
		void bitmap(const uint16_t x, const uint16_t y, const uint16_t bytew, const uint16_t h, const uint8_t bool_value, const uint8_t *bm) {
			uint16_t r, c;
			uint8_t b;
			for (r=0;r<h;r++) {
				for (c=0;c<bytew;c++) {
					/*current byte: bm[r*bytew+c]*/
					for (b=0;b<8;b++) {
						/* Colour (C) and Bitness (B)
						 * C(1) = WHITE, C(0) = BLACK
						 * B(1) = HIGH,  B(0) = LOW
						 * C B Output 
						 * 0 0 1 : Low bit with black, is white
						 * 0 1 0 : High bit with black is black
						 * 1 0 0 : low bit with white is black
						 * 1 1 1 : high bit with white is white
						 * equiv to ~(C^B)
						 * equiv to !C != !B
						 *
						 * */
						if (c>this->width) continue;
						if (r>this->height) return;
						if (((!!bool_value)!=WHITE) != (((bm[r*bytew+c] & (0x80 >> b))>>(7-b))!=1)) {
							pixel(x+b+(c*8), y+r, 0);
						} else {
							pixel(x+b+(c*8), y+r, 1);
						}
						// Old: pixel(x+b+(c*8), y+r, ((bm[r*bytew+c] & (0x80 >> b))>>(7-b)));
					}
				}
			}
			if (!printc_locked) {
				this->printc_cx=x+b+(c*8);
				this->printc_cy=y+r;
			}
		}
		uint8_t *fbr(void) {
			return this->fb;
		}
	private:
		SPIClass *scrSPI;
		uint8_t *fb, *oldfb; /*Only let edit fb, oldfb should not be editable*/
		uint8_t scl, sda, res, dc, cs, busy, printc_locked, upside_down, rotated, oldrotated; 
		uint16_t max_string_size;
		uint32_t width, height, rst_counter, printc_cx, printc_cy;
		size_t fbsiz;
		UC8253_refreshType refMode;
		bool init(void) {
			/*HWRESET*/
			digitalWrite(res, LOW);
			delay(20);
			digitalWrite(res, HIGH);
			delay(20);

			command(0x04); /* POWER ON: PON*/
			WAIT_FAILURE("POWER ON Sequence", 5);

			panelSetting();
			command(0x01); /* POWER setting: PWR */
			data(0x03); /*Default settings */
			data(0x10); /*Default settings */
			data(0x3f); /*Default settings */
			data(0x3f); /*Default settings */
			data(0x0D); /*Default settings */

			command(0x41);
			data(0x80); /*enable internal temp sensor */

			command(0x61); /*RESOLUTION SETTING: TRES*/
			//data((width>>3)<<3); /* 8 gates per pin, remove lower 3 bits */
			data(((width-1)&0xf8)); /*just take the upper 5 bits*/
			data((height-1)>>8);
			data((height-1)&0xff);

			command(0x50); /* VCOM setting */
			data(0xD7);

			WAIT_FAILURE("Initialization VCOM setting", 5);

			return true;
		}
		void command(uint8_t cmd) {
			digitalWrite(dc, LOW);
			digitalWrite(cs, LOW);
			scrSPI->transfer(cmd);
			digitalWrite(cs, HIGH);
		}
		/* UC8253 datasheet specifies that CS should be
		 * pulled high every 8 bits, so do not include multi byte transfer
		 * */
		void data(uint8_t dat) {
			digitalWrite(dc, HIGH);
			digitalWrite(cs, LOW);
			scrSPI->transfer(dat);
			digitalWrite(cs, HIGH);
		}
		void panelSetting(void) {
			uint8_t hex1=0, hex2;

			ASSERT(height<=480, height_maximum_is_480);
			ASSERT(width<=240, width_maximum_is_240);
			if (height>400) {
				hex1=0b11;
			} else if (height>320) {
				hex1=0b10;
			} else if (height>240) {
				hex1=0b01;
			} else {
				hex1=0b00;
			}
			hex1=(((((hex1<<2)|1)<<2)|(this->upside_down ? 0 : 3))<<2|3);
			hex2=0x0d;

			command(0x00); /* PANEL SETTING: PSR*/
			//data(0xdf);
			// 0b11010011 for upside down
			// 0b11011111 for upside up
			data(hex1);
			/* RES1|RES0 : 	RESOLUTION 0b11 ->480x240
			 * REG		 : 	0b0 -> load lut from otp
			 * KW/R		 : 	0b1 -> bw only
			 * UD		 : 	gate scan direction 0b1 -> scan up
			 * SHL		 : 	src shift direction 0b1 -> shift right
			 * SHD_N	 : 	booster switch 0b1 -> booster on
			 * RST_N	 : 	soft reset 0b1 -> no reset
			 * */
			data(hex2);
			/* DC|DC|DC : 	3 bits don't care
			 * VCMZ		:	VCOM Hi-Z state function 0b0 -> no effect
			 * TS_AUTO	:	Temp sensor activation 0b1
			 * TIEG		:	VGL state function 0b1
			 * NORG		:	VCOM during display 0b0 
			 * VCM_LUTZ	:	default value 0b1
			 * */
		}
		void line_h(const uint16_t sx, const uint16_t sy, const uint16_t ex, const uint16_t ey, const uint8_t bool_value, const uint16_t dx, const uint16_t dy) {
			uint16_t D=(dy<<1)-dx, y=sy, x;

			for (x=sx;x<ex;x++) {
				pixel(x, y, !!bool_value);
				if (D>0) {
					y++;
					D+=(dy-dx)<<1;
				} else D+=dy<<1;
			}
		}
		void line_v(const uint16_t sx, const uint16_t sy, const uint16_t ex, const uint16_t ey, const uint8_t bool_value, const uint16_t dx, const uint16_t dy) {
			uint16_t D=dx<<1-dy, x=sx, y;

			for (y=sy;y<ey;y++) {
				pixel(x, y, !!bool_value);
				if (D>0) {
					x++;
					D+=(dx-dy)<<1;
				} else D+=dx<<1;
			}
		}
		bool waitBusy(uint32_t wait=10000) {
			uint32_t start=millis();
			/* BUSY is active LOW */
			while (digitalRead(busy)==LOW) {
				if (millis()-start>wait) return false;
				delay(100);
			}
			return true;
		}
		uint8_t flip_byte(uint8_t byte) {
			uint8_t LUT[]={
				0x00, 0x80, 0x40, 0xC0, 0x20, 0xA0, 0x60, 0xE0, 0x10, 0x90, 0x50, 0xD0, 0x30, 0xB0, 0x70, 0xF0, 
				0x08, 0x88, 0x48, 0xC8, 0x28, 0xA8, 0x68, 0xE8, 0x18, 0x98, 0x58, 0xD8, 0x38, 0xB8, 0x78, 0xF8, 
				0x04, 0x84, 0x44, 0xC4, 0x24, 0xA4, 0x64, 0xE4, 0x14, 0x94, 0x54, 0xD4, 0x34, 0xB4, 0x74, 0xF4, 
				0x0C, 0x8C, 0x4C, 0xCC, 0x2C, 0xAC, 0x6C, 0xEC, 0x1C, 0x9C, 0x5C, 0xDC, 0x3C, 0xBC, 0x7C, 0xFC, 
				0x02, 0x82, 0x42, 0xC2, 0x22, 0xA2, 0x62, 0xE2, 0x12, 0x92, 0x52, 0xD2, 0x32, 0xB2, 0x72, 0xF2, 
				0x0A, 0x8A, 0x4A, 0xCA, 0x2A, 0xAA, 0x6A, 0xEA, 0x1A, 0x9A, 0x5A, 0xDA, 0x3A, 0xBA, 0x7A, 0xFA,
				0x06, 0x86, 0x46, 0xC6, 0x26, 0xA6, 0x66, 0xE6, 0x16, 0x96, 0x56, 0xD6, 0x36, 0xB6, 0x76, 0xF6, 
				0x0E, 0x8E, 0x4E, 0xCE, 0x2E, 0xAE, 0x6E, 0xEE, 0x1E, 0x9E, 0x5E, 0xDE, 0x3E, 0xBE, 0x7E, 0xFE,
				0x01, 0x81, 0x41, 0xC1, 0x21, 0xA1, 0x61, 0xE1, 0x11, 0x91, 0x51, 0xD1, 0x31, 0xB1, 0x71, 0xF1,
				0x09, 0x89, 0x49, 0xC9, 0x29, 0xA9, 0x69, 0xE9, 0x19, 0x99, 0x59, 0xD9, 0x39, 0xB9, 0x79, 0xF9, 
				0x05, 0x85, 0x45, 0xC5, 0x25, 0xA5, 0x65, 0xE5, 0x15, 0x95, 0x55, 0xD5, 0x35, 0xB5, 0x75, 0xF5,
				0x0D, 0x8D, 0x4D, 0xCD, 0x2D, 0xAD, 0x6D, 0xED, 0x1D, 0x9D, 0x5D, 0xDD, 0x3D, 0xBD, 0x7D, 0xFD,
				0x03, 0x83, 0x43, 0xC3, 0x23, 0xA3, 0x63, 0xE3, 0x13, 0x93, 0x53, 0xD3, 0x33, 0xB3, 0x73, 0xF3, 
				0x0B, 0x8B, 0x4B, 0xCB, 0x2B, 0xAB, 0x6B, 0xEB, 0x1B, 0x9B, 0x5B, 0xDB, 0x3B, 0xBB, 0x7B, 0xFB,
				0x07, 0x87, 0x47, 0xC7, 0x27, 0xA7, 0x67, 0xE7, 0x17, 0x97, 0x57, 0xD7, 0x37, 0xB7, 0x77, 0xF7, 
				0x0F, 0x8F, 0x4F, 0xCF, 0x2F, 0xAF, 0x6F, 0xEF, 0x1F, 0x9F, 0x5F, 0xDF, 0x3F, 0xBF, 0x7F, 0xFF
			};
			return LUT[byte];
		}
};
