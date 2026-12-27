// SPDX-License-Identifier: GPL-3.0-only
// Test-only adapter. Compile against a clean Rawfold Build 18 checkout.
// Calls the production headers directly, not a second implementation of rANS.
#include <bit>
#include <cstdlib>
#include <iostream>
#include <optional>
#include <span>
#include "codec.hpp"
#include "neural.hpp"
#include "cr3_bits.hpp"
#include "cr3_coeff.hpp"

static_assert(canon::LOW == (1u << 23) && canon::SCALE == 4096);
static_assert(neural::CHUNK == (1u << 18));

template<class T> void field(const T& seq) {
    std::cout << '|';
    bool first = true;
    for (auto x : seq) {
        if (!first) std::cout << ' ';
        std::cout << +x;
        first = false;
    }
}

struct Capture : neural::Writer {
    std::vector<int> qs, bits;
    int bit(int b, int q) {
        qs.push_back(q);
        bits.push_back(b);
        return neural::Writer::bit(b,q);
    }
    void dump(const char* kind, std::vector<int32_t> samples={}) {
        const auto out = finish();
        neural::Reader r{canon::RansRead(out,0,out.size())};
        for (size_t i=0; i<bits.size(); ++i) check(r.bit(0,qs[i])==bits[i]);
        check(r.state.p==0 && r.state.x==canon::LOW);
        std::cout << kind;
        neural::BlockWriter framed;
        for (size_t i=0; i<bits.size(); ++i) framed.bit(bits[i],qs[i]);
        framed.flush();
        field(samples); field(qs); field(bits); field(out); field(framed.out);
        std::cout << '\n';
    }
};

int main() {
    Capture{}.dump("B");
    for (U base=1; base<4096; base+=64) {
        Capture c;
        for (U q=base; q<std::min(base+64,4096u); ++q) {
            c.bit(1,q); c.bit(0,q);
        }
        c.dump("B");
    }
    for (int bit : {0,1}) {
        Capture c;
        for (int j=0; j<511; ++j) c.bit(bit,bit ? 1 : 4095);
        c.dump("B");
    }
    for (int pat : {0,1,2}) {
        Capture c;
        cr3::Counts counts;
        for (int j=0; j<1320; ++j) counts.bit(c, pat==2 ? (j*7%13 < 4) : pat);
        c.dump("A");
    }
    for (bool ll : {false,true}) {
        std::vector<int32_t> xs = {0,0,1,-1,2,-7,13,64,-65,0,2047,-8192,16383,
            -1048576,1048575,-1048576,0,1048575,0};
        Capture c;
        cr3::coefficients(c,xs,U(xs.size()),1,ll);
        auto out=c.finish();
        neural::Reader rd{canon::RansRead(out,0,out.size())};
        std::vector<int32_t> decoded(xs.size());
        cr3::coefficients(rd,decoded,U(xs.size()),1,ll);
        check(decoded==xs && rd.state.p==0 && rd.state.x==canon::LOW);
        c.dump(ll ? "L" : "D",xs);
    }
    for (U k=0; k<=15; ++k) {
        for (U x : {0u,1u,(1u<<k)-1,1u<<k,(41u<<k)-1,41u<<k,(41u<<k)+1,2097151u}) {
            ByteVec buf;
            cr3bits::Writer w(buf);
            w.rice(k,x);
            w.finish();
            cr3bits::Reader rd(buf.data(),buf.size());
            check(rd.rice(k)==x && rd.bits()==w.bits());
            std::vector<U> bits;
            for (size_t i=0; i<w.bits(); ++i) bits.push_back((buf[i/8]>>(7-i%8))&1);
            std::cout << "R|" << k << ' ' << x;
            field(bits); std::cout << '\n';
        }
    }
    for (U i=0; i<15; ++i) {
        const auto h = canon::table.enc[i];
        std::vector<U> code;
        for (int j=int(h.len)-1; j>=0; --j) code.push_back((h.val>>j)&1);
        std::cout << "H|" << i;
        field(code); std::cout << '\n';
    }
    {
        // First ten samples align exactly; their 20 logical bytes include six FF bytes.
        // The entire 5D3-sized stream is also independently read back by canon::unpack.
        Pixels a(canon::N,8192);
        a[0]=a[3]=0; a[1]=a[2]=16383;
        auto buf=canon::repack(a,2);
        U pad=0;
        auto back=canon::unpack(buf,0,buf.size(),pad);
        check(a==back && pad==2);
        std::cout << "S";
        field(std::span(a).first(10)); field(std::span(buf).first(26));
        std::cout << '\n';
    }
    {
        // One more event than CHUNK. Compare the native framing to Lean,
        // independently serializing two reference events buffers.
        neural::Writer first,second;
        neural::BlockWriter fw;
        for(U j=0; j<neural::CHUNK; ++j) { first.bit(0,1); fw.bit(0,1); }
        second.bit(1,4095); fw.bit(1,4095); fw.flush();
        std::cout << "C";
        field(first.finish()); field(second.finish()); field(fw.out);
        std::cout << '\n';
    }
    canon::Model m{};
    for (U i=0; i<canon::NC; ++i)
        for (U j=0; j<104; ++j) m.f[i][j]=(j==103 ? 79 : 39);
    m.build();
    for (U v=0; v<=32766; ++v) {
        U lo, t=canon::split(v,lo);
        canon::RansWrite w;
        w.push({uint16_t(lo),0,uint8_t(t)},m);
        auto bytes=w.finish();
        canon::RansRead rd(bytes,0,bytes.size());
        check(rd.pop(0,m)==v && rd.p==0 && rd.x==canon::LOW);
        std::cout << "T|" << v << ' ' << t << ' ' << lo << ' ' << canon::lowBits(t);
        field(bytes); std::cout << '\n';
    }
    std::cout << "END\n";
}
