// SPDX-License-Identifier: GPL-3.0-only
#include "rawfold.h"
#include "rawfold_probe.h"
#include "build18/core.hpp"
#include <limits>
#include <utility>

static_assert(RF_MAX_FILE == MAXSIZE && RF_MAX_XMP == rawarc::XMP_LIMIT);
static_assert(FOOT == RF_TAIL_BYTES && rawarc::FIXED == 120);

struct Owned {
    std::string name;
    ByteVec bytes;
    rawarc::Stamp stamp;
    uint32_t role;
};
struct rf_result {
    std::vector<Owned> files;
    uint32_t media = RF_JPEG;
};

namespace {
struct BadArgument { const char *message; };
void require(bool ok, const char *why) {
    if (!ok) throw BadArgument{why};
}

int fail(rf_error *error, int status, const char *why) noexcept {
    if (error) std::snprintf(error->message, sizeof(error->message), "%s", why);
    return status;
}

template<class Operation>
int invoke(rf_result **out, rf_error *error, Operation op) noexcept {
    if (error) error->message[0]=0;
    if (!out) return fail(error,RF_ARGUMENT,"Missing output pointer");
    *out = nullptr;
    try {
        auto result = std::make_unique<rf_result>();
        op(*result);
        *out = result.release();
        return RF_OK;
    } catch (BadArgument e) {
        return fail(error,RF_ARGUMENT,e.message);
    } catch (const std::bad_alloc&) {
        return fail(error,RF_MEMORY,"Allocation failed");
    } catch (const std::runtime_error &e) {
        return fail(error,RF_REJECTED,e.what());
    } catch (...) {
        return fail(error,RF_INTERNAL,"Codec failed");
    }
}

std::string leaf(const char *name) {
    require(name!=nullptr,"Missing name");
    std::string s(name);
    require(!s.empty() && s.size()<=1024 && s.find_first_of("/\\:")==std::string::npos,
            "Expected a leaf filename");
    return s;
}
rawarc::Stamp stamp(rf_stamp a) {
    for (auto t : {a.created,a.modified,a.accessed})
        require(t && t < (uint64_t{1}<<63),"Expected positive FILETIME ticks");
    require(!(a.attributes & ~rawarc::ATTR),"Unsupported file attributes");
    return {a.created,a.modified,a.accessed,a.attributes};
}
bool exact(const rawarc::Stamp &a,const rawarc::Stamp &b) {
    return a.equivalent(b) && a.accessed==b.accessed;
}
ByteVec bytes(const uint8_t *p,size_t n,bool side=false) {
    if (!n && side) return {};
    require(n && p && n <= (side ? RF_MAX_XMP : RF_MAX_FILE),"Missing input or size exceeds limit");
    return ByteVec(p,p+n);
}
std::string lower(std::string name) {
    for (auto &c : name) if (c>='A' && c<='Z') c=char(c-'A'+'a');
    return name;
}

// Entry::open strips the outer footer and sidecars only from a private copy.
// Full recovery also validates the recorded source digest.
rf_result decode(ByteVec body,bool picture) {
    rf_result r;
    rawarc::Entry e;
    auto hint=rf_probe_tail(body.data(),body.size());
    check(hint!=RF_NO_HINT,"No Rawfold footer");
    bool wrapped=rawarc::wrapped(body);
    if (wrapped) e.open(body);
    else {
        auto h=info(body);
        e.prefix=h.app+h.jlen;
        e.original=h.orig;
    }
    r.media=cr3preview::isHeic(body) ? RF_HEIC : RF_JPEG;
    if (picture) {
        check(e.prefix<=body.size());
        body.resize(e.prefix);
        r.files.push_back({"",std::move(body),{},RF_PREVIEW});
        return r;
    }
    auto raw=wrapped ? e.expand(body) : restore(body);
    check(raw.size()==e.original,"Restored length mismatch");
    if (wrapped) check(sha(raw,raw.size())==e.source,"Restored RAW digest mismatch");
    r.files.push_back({std::move(e.name),std::move(raw),e.stamp,RF_RAW});
    for (auto &s:e.sides)
        r.files.push_back({std::move(s.name),std::move(s.raw),s.stamp,s.form});
    return r;
}

void encode(const rf_file *in,size_t count,uint32_t profile,rf_result &r) {
    require(in && count>=1 && count<=3 && in[0].role==RF_RAW,"Expected RAW then up to two XMPs");
    require(profile==RF_STANDARD || profile==RF_HIGH,"Unknown profile");
    rawarc::Entry entry;
    entry.name=leaf(in[0].name);
    auto ext=rawarc::type(entry.name);
    entry.stamp=stamp(in[0].stamp);
    auto raw=bytes(in[0].data,in[0].size);
    for (size_t i=1;i<count;++i) {
        auto &s=in[i];
        require(s.role>in[i-1].role && s.role<=RF_XMP_FULL,"Unordered or duplicate XMP");
        auto name=leaf(s.name);
        auto base=s.role==RF_XMP_STEM ? entry.name.substr(0,entry.name.rfind('.')) : entry.name;
        require(lower(name)==lower(base+".xmp"),"XMP name does not match RAW");
        entry.sides.push_back({s.role,name,bytes(s.data,s.size,true),stamp(s.stamp)});
    }
    const bool high=profile==RF_HIGH;
    ByteVec packed;
    if (ext=="CR2") {
        packed=pack(raw,high ? "pack-refine" : "pack-balanced",true);
        auto h=info(packed);
        entry.prefix=h.app+h.jlen;
    } else {
        packed=entry.generic(raw,high,false);
    }
    entry.seal(packed,raw);

    // A verified in-memory candidate, not a claim about a subsequent disk write.
    auto back=decode(packed,false);
    check(back.files.size()==count,"Sidecar count mismatch");
    for (size_t i=0;i<count;++i) {
        auto &f=back.files[i];
        check(f.name==in[i].name && f.role==in[i].role && exact(f.stamp,stamp(in[i].stamp))
              && f.bytes.size()==in[i].size
              && (!in[i].size || std::memcmp(f.bytes.data(),in[i].data,in[i].size)==0),
              "Round trip mismatch; archive refused");
    }
    r.media=back.media;
    r.files.push_back({"",std::move(packed),{},RF_ARCHIVE});
}
} // namespace

extern "C" {
uint32_t rf_version(void) { return RF_ABI_VERSION; }
int rf_archive(const rf_file *in,size_t n,uint32_t profile,rf_result **out,rf_error *err) {
    return invoke(out,err,[&](rf_result &r) { encode(in,n,profile,r); });
}
int rf_restore(const uint8_t *p,size_t n,rf_result **out,rf_error *err) {
    return invoke(out,err,[&](rf_result &r) { r=decode(bytes(p,n),false); });
}
int rf_preview(const uint8_t *p,size_t n,rf_result **out,rf_error *err) {
    return invoke(out,err,[&](rf_result &r) { r=decode(bytes(p,n),true); });
}
size_t rf_count(const rf_result *r) { return r ? r->files.size() : 0; }
uint32_t rf_preview_media(const rf_result *r) { return r ? r->media : 0; }
int rf_get(const rf_result *r,size_t i,rf_file *out) {
    if (!out) return RF_ARGUMENT;
    *out={};
    if (!r || i>=r->files.size()) return RF_ARGUMENT;
    auto &f=r->files[i];
    auto a=f.stamp;
    *out={f.name.c_str(),f.bytes.data(),f.bytes.size(),
          {a.created,a.modified,a.accessed,a.attrs},f.role};
    return RF_OK;
}
void rf_release(rf_result *r) { delete r; }
}
