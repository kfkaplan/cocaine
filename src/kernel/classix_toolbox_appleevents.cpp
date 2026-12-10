#include "kernel/classix_toolbox_internal.h"

#include <algorithm>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <map>
#include <string>
#include <vector>

using namespace classix_tb;
namespace {
constexpr uint32_t wild = 0x2a2a2a2a, listType = 0x6c697374, recordType = 0x7265636f;
constexpr uint32_t eventType = 0x61657674, textType = 0x54455854, longType = 0x6c6f6e67;
constexpr uint32_t shortType = 0x73686f72, enumType = 0x656e756d, typeType = 0x74797065;
constexpr int16_t notFound = -1701, coercionFail = -1700, wrongType = -1703, notDesc = -1704, badItem = -1705;
struct Value { uint32_t type = 0; std::vector<uint8_t> bytes; };
struct Item { uint32_t key; bool attribute; Value value; };
struct Coercion { uint32_t proc, refcon; bool desc; };
struct Context { std::map<uint64_t, Coercion> coercions[2]; Value current; bool hasCurrent = false; uint8_t interaction = 1; };
std::map<Globals*, Context> contexts;
uint64_t key(uint32_t a, uint32_t b) { return uint64_t(a) << 32 | b; }
void result(State* s, int e) { s->r3 = static_cast<uint32_t>(static_cast<int32_t>(e)); }
bool readValue(Globals* g, State* s, uint32_t p, Value& v) {
  if (!valid(g,p,8)) return false;
  v.type = r32(g,p); uint32_t h = r32(g,p+4);
  if (!h) { v.bytes.clear(); return v.type == 0; }
  if (!valid(g,h,4)) return false;
  uint32_t n = handle_size(g,s,h), data = deref(g,h);
  if (n && !valid(g,data,n)) return false;
  v.bytes.clear(); if (n) v.bytes.assign(ptr(g,data),ptr(g,data)+n); return true;
}
int writeValue(Globals* g, State* s, uint32_t p, const Value& v) {
  if (!valid(g,p,8)) return kParamErr;
  uint32_t h = handle_from_bytes(g,s,v.bytes.empty() ? nullptr : v.bytes.data(),v.bytes.size());
  if (!h) return kMemFullErr;
  w32(g,p,v.type); w32(g,p+4,h); return 0;
}
bool bytesValue(Globals* g,uint32_t t,uint32_t p,uint32_t n,Value& v) {
  if (static_cast<int32_t>(n)<0 || (n && !valid(g,p,n))) return false;
  v.type=t; v.bytes.clear(); if(n) v.bytes.assign(ptr(g,p),ptr(g,p)+n); return true;
}
void append32(std::vector<uint8_t>& b,uint32_t n) { b.push_back(n>>24); b.push_back(n>>16); b.push_back(n>>8); b.push_back(n); }
uint32_t get32(const std::vector<uint8_t>& b,size_t p) { return uint32_t(b[p])<<24|uint32_t(b[p+1])<<16|uint32_t(b[p+2])<<8|b[p+3]; }
bool unpack(const Value& v,std::vector<Item>& items) {
  if (v.type!=listType && v.type!=recordType && v.type!=eventType) return false;
  if (v.bytes.size()<8 || get32(v.bytes,0)!=0x43414531) return false;
  uint32_t n=get32(v.bytes,4); size_t p=8;
  for(uint32_t i=0;i<n;++i) {
    if(p+16>v.bytes.size()) return false;
    Item x{get32(v.bytes,p),get32(v.bytes,p+4)!=0,{get32(v.bytes,p+8),{}}}; uint32_t len=get32(v.bytes,p+12); p+=16;
    if(len>v.bytes.size()-p) return false;
    x.value.bytes.assign(v.bytes.begin()+p,v.bytes.begin()+p+len); p+=len; items.push_back(std::move(x));
  }
  return p==v.bytes.size();
}
void pack(Value& v,const std::vector<Item>& items) {
  v.bytes.clear(); append32(v.bytes,0x43414531); append32(v.bytes,items.size());
  for(const auto& x:items) { append32(v.bytes,x.key); append32(v.bytes,x.attribute); append32(v.bytes,x.value.type); append32(v.bytes,x.value.bytes.size()); v.bytes.insert(v.bytes.end(),x.value.bytes.begin(),x.value.bytes.end()); }
}
int save(Globals* g,State* s,uint32_t d,const Value& v) {
  if (!valid(g,d,8)) return notDesc; uint32_t h=r32(g,d+4);
  if (!valid(g,h,4)) return notDesc;
  int e=set_handle_size(g,s,h,v.bytes.size()); if(e) return e;
  uint32_t p=deref(g,h); if (!v.bytes.empty()) { if(!valid(g,p,v.bytes.size())) return kMemFullErr; std::memcpy(ptr(g,p),v.bytes.data(),v.bytes.size()); }
  w32(g,d,v.type); return 0;
}
int loadItems(Globals* g,State* s,uint32_t d,Value& v,std::vector<Item>& items) {
  if(!readValue(g,s,d,v)) return notDesc;
  return unpack(v,items) ? 0 : wrongType;
}
int locate(const std::vector<Item>& xs,uint32_t index,bool keyed,bool attr) {
  uint32_t n=0; for(size_t i=0;i<xs.size();++i) if(xs[i].attribute==attr) {
    if(keyed ? xs[i].key==index : ++n==index) return static_cast<int>(i);
  }
  return -1;
}
int put(Globals* g,State* s,uint32_t d,uint32_t index,bool keyed,bool attr,const Value& value) {
  Value v; std::vector<Item> xs; int e=loadItems(g,s,d,v,xs); if(e) return e;
  if(attr && v.type!=eventType) return wrongType;
  int i=locate(xs,index,keyed,attr);
  if(!keyed && index && i<0) return badItem;
  if(i>=0) xs[i].value=value; else xs.push_back({keyed?index:0,attr,value});
  pack(v,xs); return save(g,s,d,v);
}
int get(Globals* g,State* s,uint32_t d,uint32_t index,bool keyed,bool attr,Item& item) {
  Value v; std::vector<Item> xs; int e=loadItems(g,s,d,v,xs); if(e) return e;
  int i=locate(xs,index,keyed,attr); if(i<0) return keyed?notFound:badItem; item=xs[i]; return 0;
}
int removeItem(Globals* g,State* s,uint32_t d,uint32_t index,bool keyed) {
  Value v; std::vector<Item> xs; int e=loadItems(g,s,d,v,xs); if(e) return e;
  int i=locate(xs,index,keyed,false); if(i<0) return keyed?notFound:badItem;
  xs.erase(xs.begin()+i); pack(v,xs); return save(g,s,d,v);
}
bool numeric(uint32_t t) { return t==shortType||t==longType||t==enumType||t==typeType; }
int coerce(Globals* g,State* s,const Value& src,uint32_t to,Value& dst) {
  if(to==wild || src.type==to) { dst=src; return 0; }
  auto& c=contexts[g]; for(int sys=0;sys<2;++sys) {
    auto it=c.coercions[sys].find(key(src.type,to)); if(it==c.coercions[sys].end()) continue;
    Scratch in(g,8), out(g,8), data(g,src.bytes.size());
    if(!src.bytes.empty()) std::memcpy(data.data(),src.bytes.data(),src.bytes.size());
    uint32_t rc;
    if(it->second.desc) { int e=writeValue(g,s,in.address(),src); if(e) return e; rc=classix_toolbox_call_guest(g,s,it->second.proc,0x00003fe0,{in.address(),to,it->second.refcon,out.address()}); call(InterfaceLib_DisposeHandle,g,s,{r32(g,in.address()+4)}); }
    else rc=classix_toolbox_call_guest(g,s,it->second.proc,0x000fffe0,{src.type,data.address(),static_cast<uint32_t>(src.bytes.size()),to,it->second.refcon,out.address()});
    if(static_cast<int32_t>(rc)) return static_cast<int16_t>(rc);
    if(!readValue(g,s,out.address(),dst)) return notDesc;
    if(r32(g,out.address()+4)) call(InterfaceLib_DisposeHandle,g,s,{r32(g,out.address()+4)});
    return 0;
  }
  if(src.type==0x616c6973 && to==0x66737320) {
    uint32_t h=handle_from_bytes(g,s,src.bytes.data(),src.bytes.size()); if(!h) return kMemFullErr;
    Scratch spec(g,70), changed(g,1); int e=static_cast<int16_t>(call(InterfaceLib_ResolveAlias,g,s,{0,h,spec.address(),changed.address()}));
    call(InterfaceLib_DisposeHandle,g,s,{h}); if(e) return coercionFail;
    dst.type=to; dst.bytes.assign(spec.data(),spec.data()+70); return 0;
  }
  int32_t n=0;
  if(numeric(src.type)) {
    size_t sz=src.type==shortType?2:4; if(src.bytes.size()!=sz) return coercionFail;
    n=sz==2?static_cast<int16_t>(uint16_t(src.bytes[0]<<8|src.bytes[1])):static_cast<int32_t>(get32(src.bytes,0));
  } else if(src.type==textType) {
    std::string str(src.bytes.begin(),src.bytes.end()); char* end=nullptr; long x=std::strtol(str.c_str(),&end,10);
    if(end==str.c_str() || *end || x<INT32_MIN || x>INT32_MAX) return coercionFail; n=static_cast<int32_t>(x);
  } else return coercionFail;
  dst.type=to; dst.bytes.clear();
  if(to==textType) { auto str=std::to_string(n); dst.bytes.assign(str.begin(),str.end()); }
  else if(numeric(to)) { if(to==shortType) { if(n<INT16_MIN||n>INT16_MAX) return coercionFail; dst.bytes.push_back(n>>8); dst.bytes.push_back(n); } else append32(dst.bytes,n); }
  else return coercionFail; return 0;
}
int copyOut(Globals* g,const Value& v,uint32_t typep,uint32_t data,uint32_t max,uint32_t sizep) {
  if(typep && !valid(g,typep,4)) return kParamErr; if(sizep && !valid(g,sizep,4)) return kParamErr;
  uint32_t n=std::min<uint32_t>(v.bytes.size(),max); if(n && !valid(g,data,n)) return kParamErr;
  out32(g,typep,v.type); out32(g,sizep,v.bytes.size()); if(n) std::memcpy(ptr(g,data),v.bytes.data(),n); return 0;
}
}

CLASSIX_TOOLBOX(AECreateDesc) { Value v; result(state,bytesValue(globals,state->r3,state->r4,state->r5,v)?writeValue(globals,state,state->r6,v):kParamErr); }
CLASSIX_TOOLBOX(AEDisposeDesc) {
  uint32_t d=state->r3; if(!valid(globals,d,8)) return result(state,kParamErr);
  uint32_t h=r32(globals,d+4); if(h) { if(!valid(globals,h,4)) return result(state,notDesc); call(InterfaceLib_DisposeHandle,globals,state,{h}); }
  w32(globals,d,0); w32(globals,d+4,0); result(state,0);
}
CLASSIX_TOOLBOX(AEDuplicateDesc) { Value v; result(state,readValue(globals,state,state->r3,v)?writeValue(globals,state,state->r4,v):notDesc); }
CLASSIX_TOOLBOX(AECreateList) {
  if(state->r4 && !valid(globals,state->r3,state->r4)) return result(state,kParamErr);
  Value v; v.type=state->r5?recordType:listType; pack(v,{}); result(state,writeValue(globals,state,state->r6,v));
}
CLASSIX_TOOLBOX(AECountItems) {
  Value v; std::vector<Item> xs; int e=loadItems(globals,state,state->r3,v,xs);
  if(!e) { if(!valid(globals,state->r4,4)) e=kParamErr; else w32(globals,state->r4,std::count_if(xs.begin(),xs.end(),[](const Item& x){return !x.attribute;})); } result(state,e);
}
CLASSIX_TOOLBOX(AEDeleteItem) { result(state,removeItem(globals,state,state->r3,state->r4,false)); }
CLASSIX_TOOLBOX(AEDeleteParam) { result(state,removeItem(globals,state,state->r3,state->r4,true)); }
CLASSIX_TOOLBOX(AEPutDesc) { Value v; result(state,readValue(globals,state,state->r5,v)?put(globals,state,state->r3,state->r4,false,false,v):notDesc); }
CLASSIX_TOOLBOX(AEPutPtr) { Value v; result(state,bytesValue(globals,state->r5,state->r6,state->r7,v)?put(globals,state,state->r3,state->r4,false,false,v):kParamErr); }
#define PUT_DESC(name,attr) CLASSIX_TOOLBOX(name) { Value v; result(state,readValue(globals,state,state->r5,v)?put(globals,state,state->r3,state->r4,true,attr,v):notDesc); }
PUT_DESC(AEPutParamDesc,false)
PUT_DESC(AEPutAttributeDesc,true)
#define PUT_PTR(name,attr) CLASSIX_TOOLBOX(name) { Value v; result(state,bytesValue(globals,state->r5,state->r6,state->r7,v)?put(globals,state,state->r3,state->r4,true,attr,v):kParamErr); }
PUT_PTR(AEPutParamPtr,false)
PUT_PTR(AEPutAttributePtr,true)
#define GET_DESC(name,keyed,attr,nth) CLASSIX_TOOLBOX(name) { Item x{}; Value v; int e=get(globals,state,state->r3,state->r4,keyed,attr,x); if(!e) e=coerce(globals,state,x.value,state->r5,v); if(!e) { if(nth && state->r6 && !valid(globals,state->r6,4)) e=kParamErr; else { if(nth) out32(globals,state->r6,x.key); e=writeValue(globals,state,nth?state->r7:state->r6,v); } } result(state,e); }
GET_DESC(AEGetNthDesc,false,false,true)
GET_DESC(AEGetParamDesc,true,false,false)
GET_DESC(AEGetAttributeDesc,true,true,false)
#define GET_PTR(name,keyed,attr,nth) CLASSIX_TOOLBOX(name) { Item x{}; Value v; int e=get(globals,state,state->r3,state->r4,keyed,attr,x); if(!e) e=coerce(globals,state,x.value,state->r5,v); if(!e) { if(nth && state->r6 && !valid(globals,state->r6,4)) e=kParamErr; else { if(nth) out32(globals,state->r6,x.key); e=nth?copyOut(globals,v,state->r7,state->r8,state->r9,state->r10):copyOut(globals,v,state->r6,state->r7,state->r8,state->r9); } } result(state,e); }
GET_PTR(AEGetNthPtr,false,false,true)
GET_PTR(AEGetParamPtr,true,false,false)
GET_PTR(AEGetAttributePtr,true,true,false)
#define SIZE_ITEM(name,keyed,attr) CLASSIX_TOOLBOX(name) { Item x{}; int e=get(globals,state,state->r3,state->r4,keyed,attr,x); if(!e) { if((state->r5&&!valid(globals,state->r5,4))||(state->r6&&!valid(globals,state->r6,4))) e=kParamErr; else { out32(globals,state->r5,x.value.type); out32(globals,state->r6,x.value.bytes.size()); } } result(state,e); }
SIZE_ITEM(AESizeOfNthItem,false,false)
SIZE_ITEM(AESizeOfParam,true,false)
SIZE_ITEM(AESizeOfAttribute,true,true)
CLASSIX_TOOLBOX(AECoerceDesc) { Value src,dst; int e=readValue(globals,state,state->r3,src)?coerce(globals,state,src,state->r4,dst):notDesc; if(!e) e=writeValue(globals,state,state->r5,dst); result(state,e); }
CLASSIX_TOOLBOX(AECoercePtr) { Value src,dst; int e=bytesValue(globals,state->r3,state->r4,state->r5,src)?coerce(globals,state,src,state->r6,dst):kParamErr; if(!e) e=writeValue(globals,state,state->r7,dst); result(state,e); }
CLASSIX_TOOLBOX(AEInstallCoercionHandler) { if(!state->r5) return result(state,kParamErr); contexts[globals].coercions[state->r8!=0][key(state->r3,state->r4)]={state->r5,state->r6,state->r7!=0}; result(state,0); }
CLASSIX_TOOLBOX(AEGetCoercionHandler) { auto& m=contexts[globals].coercions[state->r8!=0]; auto i=m.find(key(state->r3,state->r4)); if(i==m.end()) return result(state,-1717); if(!valid(globals,state->r5,4)||!valid(globals,state->r6,4)||!valid(globals,state->r7)) return result(state,kParamErr); w32(globals,state->r5,i->second.proc); w32(globals,state->r6,i->second.refcon); w8(globals,state->r7,i->second.desc); result(state,0); }
CLASSIX_TOOLBOX(AERemoveCoercionHandler) { auto& m=contexts[globals].coercions[state->r6!=0]; auto i=m.find(key(state->r3,state->r4)); if(i==m.end()||i->second.proc!=state->r5) return result(state,-1717); m.erase(i); result(state,0); }
CLASSIX_TOOLBOX(AECreateAppleEvent) {
  Value v; v.type=eventType; std::vector<Item> xs; Value x{typeType,{}}; append32(x.bytes,state->r3); xs.push_back({0x6576636c,true,x}); x.bytes.clear(); append32(x.bytes,state->r4); xs.push_back({0x65766964,true,x});
  if(state->r5) { if(!readValue(globals,state,state->r5,x)) return result(state,notDesc); xs.push_back({0x61646472,true,x}); }
  x={shortType,{uint8_t(state->r6>>8),uint8_t(state->r6)}}; xs.push_back({0x72746964,true,x}); x={longType,{}}; append32(x.bytes,state->r7); xs.push_back({0x7472616e,true,x}); pack(v,xs); result(state,writeValue(globals,state,state->r8,v));
}
CLASSIX_TOOLBOX(AEPutArray) {
  uint32_t kind=state->r4, p=state->r5, type=state->r6, size=state->r7, count=state->r8;
  if(kind>4 || static_cast<int32_t>(count)<0 || count>100000) return result(state,kParamErr);
  uint32_t stride=kind==2?4:kind==3?8:kind==4?12:size;
  if((kind<2 && static_cast<int32_t>(size)<0) || (stride && count>UINT32_MAX/stride) || (stride*count && !valid(globals,p,stride*count))) return result(state,kParamErr);
  Value v; std::vector<Item> xs; int e=loadItems(globals,state,state->r3,v,xs); if(e) return result(state,e);
  for(uint32_t i=0;i<count;++i) {
    uint32_t pos=p+i*stride, itemKey=0; Value x;
    if(kind==3 || kind==4) { if(kind==4) { itemKey=r32(globals,pos); pos+=4; } if(!readValue(globals,state,pos,x)) return result(state,notDesc); }
    else if(kind==2) { uint32_t h=r32(globals,pos); if(!valid(globals,h,4)) return result(state,notDesc); uint32_t n=handle_size(globals,state,h); if(!bytesValue(globals,type,deref(globals,h),n,x)) return result(state,notDesc); }
    else if(!bytesValue(globals,type,pos,size,x)) return result(state,kParamErr);
    xs.push_back({itemKey,false,std::move(x)});
  }
  pack(v,xs); result(state,save(globals,state,state->r3,v));
}
CLASSIX_TOOLBOX(AEGetArray) {
  Value v; std::vector<Item> xs; int e=loadItems(globals,state,state->r3,v,xs); if(e) return result(state,e);
  uint32_t kind=state->r4; if(kind>4 || (state->r7&&!valid(globals,state->r7,4)) || (state->r8&&!valid(globals,state->r8,4)) || !valid(globals,state->r9,4)) return result(state,kParamErr);
  uint32_t type=0,size=0,count=0,used=0; std::vector<uint32_t> allocated;
  for(auto& x:xs) if(!x.attribute) {
    if(!count) { type=x.value.type; size=x.value.bytes.size(); }
    if(kind<3 && type!=x.value.type) { e=wrongType; break; }
    if(kind<2 && size!=x.value.bytes.size()) { e=wrongType; break; }
    uint32_t stride=kind==2?4:kind==3?8:kind==4?12:size;
    if(used>state->r6 || stride>state->r6-used) { e=-1741; break; }
    uint32_t pos=state->r5+used; if(stride&&!valid(globals,pos,stride)) { e=kParamErr; break; }
    if(kind<2) { if(stride) std::memcpy(ptr(globals,pos),x.value.bytes.data(),stride); }
    else { if(kind==4) { w32(globals,pos,x.key); pos+=4; } uint32_t h=handle_from_bytes(globals,state,x.value.bytes.empty()?nullptr:x.value.bytes.data(),x.value.bytes.size()); if(!h) { e=kMemFullErr; break; } allocated.push_back(h); if(kind>=3) { w32(globals,pos,x.value.type); pos+=4; } w32(globals,pos,h); }
    used+=stride; ++count;
  }
  if(e) { for(uint32_t h:allocated) call(InterfaceLib_DisposeHandle,globals,state,{h}); return result(state,e); }
  if(kind<3) out32(globals,state->r7,type); if(kind<2) out32(globals,state->r8,size); w32(globals,state->r9,count); result(state,0);
}

namespace {
uint32_t attrWord(const Value& v,uint32_t k) { std::vector<Item> xs; if(!unpack(v,xs)) return 0; int i=locate(xs,k,true,true); return i>=0 && xs[i].value.bytes.size()==4?get32(xs[i].value.bytes,0):0; }
int dispatch(Globals* g,State* s,const Value& event,uint32_t reply) {
  uint32_t cls=attrWord(event,0x6576636c), id=attrWord(event,0x65766964); uint64_t k=key(cls,id);
  InterfaceLib::Globals::AppleEventHandler* handler=nullptr;
  for(int sys=0;sys<2 && !handler;++sys) { auto i=g->appleEventHandlers[sys].find(k); if(i!=g->appleEventHandlers[sys].end()) handler=&i->second; }
  if(!handler) return -1708;
  auto& ctx=contexts[g]; Value previous=ctx.current; bool had=ctx.hasCurrent; ctx.current=event; ctx.hasCurrent=true;
  Scratch in(g,8), localReply(g,8); int e=writeValue(g,s,in.address(),event);
  if(!e) { Value empty; empty.type=eventType; pack(empty,{}); if(!reply) reply=localReply.address(); if(!valid(g,reply,8)) e=kParamErr; else { e=writeValue(g,s,reply,empty); if(!e) e=static_cast<int16_t>(classix_toolbox_call_guest(g,s,handler->handler,0x00000fe0,{in.address(),reply,handler->refcon})); } }
  if(r32(g,in.address()+4)) call(InterfaceLib_DisposeHandle,g,s,{r32(g,in.address()+4)});
  if(reply==localReply.address() && r32(g,reply+4)) call(InterfaceLib_DisposeHandle,g,s,{r32(g,reply+4)});
  ctx.current=std::move(previous); ctx.hasCurrent=had; return e;
}
bool selfAddress(const Value& v) {
  if(v.type==0 || v.type==0x6e756c6c) return true;
  if(v.type!=0x70736e20 || v.bytes.size()!=8) return false;
  return get32(v.bytes,0)==0 && (get32(v.bytes,4)==2 || get32(v.bytes,4)==0x2000);
}
struct HighEvent { std::vector<uint8_t> record, data; uint32_t refcon; };
std::map<Globals*,std::vector<HighEvent>> highEvents;
}
CLASSIX_TOOLBOX(AEProcessAppleEvent) {
  uint32_t p=state->r3; if(!valid(globals,p,16)) return result(state,kParamErr); if(r16(globals,p)!=23) return result(state,kParamErr);
  auto& q=highEvents[globals]; uint32_t cls=r32(globals,p+2), id=r32(globals,p+6); Value ev;
  if(!q.empty() && q.front().data.size()>=8) { auto& h=q.front(); uint32_t d=get32(h.data,0); if(d==eventType) { ev.type=d; ev.bytes.assign(h.data.begin()+8,h.data.end()); } }
  if(ev.type!=eventType) { ev.type=eventType; Value x{typeType,{}}; append32(x.bytes,cls); std::vector<Item> xs{{0x6576636c,true,x}}; x.bytes.clear(); append32(x.bytes,id); xs.push_back({0x65766964,true,x}); pack(ev,xs); }
  if(!q.empty()) q.erase(q.begin()); result(state,dispatch(globals,state,ev,0));
}
CLASSIX_TOOLBOX(AESend) {
  Value ev; if(!readValue(globals,state,state->r3,ev) || ev.type!=eventType) return result(state,notDesc);
  std::vector<Item> xs; if(!unpack(ev,xs)) return result(state,notDesc); int i=locate(xs,0x61646472,true,true);
  if(i>=0 && !selfAddress(xs[i].value)) return result(state,-600);
  result(state,dispatch(globals,state,ev,state->r4));
}
CLASSIX_TOOLBOX(AEGetTheCurrentEvent) { auto& c=contexts[globals]; result(state,c.hasCurrent?writeValue(globals,state,state->r3,c.current):notFound); }
CLASSIX_TOOLBOX(AESetTheCurrentEvent) { auto& c=contexts[globals]; if(!state->r3) { c.hasCurrent=false; return result(state,0); } Value v; if(!readValue(globals,state,state->r3,v)||v.type!=eventType) return result(state,notDesc); c.current=std::move(v); c.hasCurrent=true; result(state,0); }
CLASSIX_TOOLBOX(AESuspendTheCurrentEvent) { Value v; if(!readValue(globals,state,state->r3,v)||v.type!=eventType) return result(state,notDesc); result(state,0); }
CLASSIX_TOOLBOX(AEResumeTheCurrentEvent) { Value v; if(!readValue(globals,state,state->r3,v)||v.type!=eventType) return result(state,notDesc); if(state->r5) state->r3=classix_toolbox_call_guest(globals,state,state->r5,0x00000fe0,{state->r3,state->r4,state->r6}); else result(state,dispatch(globals,state,v,state->r4)); }
CLASSIX_TOOLBOX(AEResetTimer) { result(state,0); }
CLASSIX_TOOLBOX(AEInteractWithUser) { result(state,0); }
CLASSIX_TOOLBOX(AEGetInteractionAllowed) { if(!valid(globals,state->r3,1)) return result(state,kParamErr); w8(globals,state->r3,contexts[globals].interaction); result(state,0); }
CLASSIX_TOOLBOX(AESetInteractionAllowed) { if(state->r3>2) return result(state,kParamErr); contexts[globals].interaction=state->r3; result(state,0); }
CLASSIX_TOOLBOX(PostHighLevelEvent) {
  if(!valid(globals,state->r3,16)) return result(state,kParamErr);
  uint32_t receiver=state->r4; if(receiver && (!valid(globals,receiver,8)||r32(globals,receiver)!=0||(r32(globals,receiver+4)!=2&&r32(globals,receiver+4)!=0x2000))) return result(state,-600);
  if(state->r7 && !valid(globals,state->r6,state->r7)) return result(state,kParamErr);
  HighEvent h; h.record.assign(ptr(globals,state->r3),ptr(globals,state->r3)+16); h.refcon=state->r5; if(state->r7) h.data.assign(ptr(globals,state->r6),ptr(globals,state->r6)+state->r7); highEvents[globals].push_back(std::move(h)); result(state,0);
}
CLASSIX_TOOLBOX(AcceptHighLevelEvent) { auto& q=highEvents[globals]; if(q.empty()) return result(state,-607); if(!valid(globals,state->r6,4)) return result(state,kParamErr); auto& h=q.front(); uint32_t n=std::min<uint32_t>(r32(globals,state->r6),h.data.size()); if(n&&!valid(globals,state->r5,n)) return result(state,kParamErr); if(state->r3&&valid(globals,state->r3,8)) { w32(globals,state->r3,0); w32(globals,state->r3+4,0x2000); } out32(globals,state->r4,h.refcon); if(n) std::memcpy(ptr(globals,state->r5),h.data.data(),n); w32(globals,state->r6,h.data.size()); if(n<h.data.size()) return result(state,-607); q.erase(q.begin()); result(state,0); }
CLASSIX_TOOLBOX(GetSpecificHighLevelEvent) { if(state->r5&&valid(globals,state->r5,2)) w16(globals,state->r5,0); state->r3=highEvents[globals].empty()?0:1; }
CLASSIX_TOOLBOX(GetPortNameFromProcessSerialNumber) { result(state,-600); }
CLASSIX_TOOLBOX(GetProcessSerialNumberFromPortName) { result(state,-600); }
#define LAUNCH(name) CLASSIX_TOOLBOX(name) { std::fprintf(stderr,"cocaine: Classic " #name " cannot launch another application\n"); result(state,-600); }
LAUNCH(LaunchApplication)
LAUNCH(LaunchControlPanel)
LAUNCH(LaunchDeskAccessory)

namespace {
struct Component { uint32_t id=0, type=0, subtype=0, manufacturer=0, flags=0, mask=0, entry=0, name=0, info=0, icon=0, refcon=0, capture=0; int16_t resourceFile=-1; uint32_t resourceType=0; int16_t resourceId=0; uint32_t connection=0, codeHandle=0; };
struct Instance { uint32_t id=0, component=0, storage=0, a5=0, target=0; int16_t error=0; };
struct Registry { std::vector<Component> components; std::vector<Instance> instances; uint32_t seed=1; };
std::map<Globals*,Registry> registries;
Component* component(Globals* g,uint32_t id) { auto& cs=registries[g].components; auto i=std::find_if(cs.begin(),cs.end(),[&](const Component& c){return c.id==id;}); return i==cs.end()?nullptr:&*i; }
Instance* instance(Globals* g,uint32_t id) { auto& is=registries[g].instances; auto i=std::find_if(is.begin(),is.end(),[&](const Instance& c){return c.id==id;}); return i==is.end()?nullptr:&*i; }
bool matches(Globals* g,const Component& c,uint32_t desc) { if(!desc) return true; if(!valid(g,desc,20)) return false; uint32_t t=r32(g,desc), sub=r32(g,desc+4), m=r32(g,desc+8), f=r32(g,desc+12), mask=r32(g,desc+16); return (!t||t==c.type)&&(!sub||sub==c.subtype)&&(!m||m==c.manufacturer)&&!((f^c.flags)&mask); }
uint32_t findComponent(Globals* g,uint32_t after,uint32_t d) { bool found=after==0; for(auto& c:registries[g].components) { if(found && matches(g,c,d)) return c.id; if(c.id==after) found=true; } return 0; }
uint32_t registerComponent(Globals* g,State* s,uint32_t d,uint32_t entry,uint32_t name,uint32_t info,uint32_t icon) {
  if(!valid(g,d,20)) return 0; uint32_t id=new_ptr(g,s,4); if(!id) return 0;
  Component c; c.id=id; c.type=r32(g,d); c.subtype=r32(g,d+4); c.manufacturer=r32(g,d+8); c.flags=r32(g,d+12); c.mask=r32(g,d+16); c.entry=entry; c.name=name; c.info=info; c.icon=icon;
  auto& r=registries[g]; r.components.push_back(c); ++r.seed; return id;
}
uint32_t invokeComponent(Globals* g,State* s,uint32_t ci,int16_t selector,std::initializer_list<uint32_t> args) {
  Instance* inst=instance(g,ci); if(!inst) return err(-3000); Component* c=component(g,inst->component); if(!c||!c->entry) return err(-3000);
  uint32_t proc=c->entry, storage=inst->storage; Scratch params(g,4+4*args.size()); w8(g,params.address(),0); w8(g,params.address()+1,4*args.size()); w16(g,params.address()+2,selector); unsigned i=0; for(auto a:args) w32(g,params.address()+4+4*i++,a);
  return classix_toolbox_call_guest(g,s,proc,0x000003f0,{params.address(),storage});
}
uint32_t openComponent(Globals* g,State* s,uint32_t id) {
  if(!component(g,id) || !component(g,id)->entry) return 0; uint32_t p=new_ptr(g,s,4); if(!p) return 0; registries[g].instances.push_back({p,id});
  int32_t rc=static_cast<int32_t>(invokeComponent(g,s,p,-1,{p})); if(rc) { auto& is=registries[g].instances; is.erase(std::remove_if(is.begin(),is.end(),[&](const Instance& x){return x.id==p;}),is.end()); call(InterfaceLib_DisposePtr,g,s,{p}); return 0; } return p;
}
uint32_t findDefault(Globals* g,State*,uint32_t type,uint32_t subtype) { Scratch d(g,20); w32(g,d.address(),type); w32(g,d.address()+4,subtype); return findComponent(g,0,d.address()); }
int copyHandle(Globals* g,State* s,uint32_t from,uint32_t to) { if(!to) return 0; if(!valid(g,to,4)) return kParamErr; if(!from) return set_handle_size(g,s,to,0); if(!valid(g,from,4)) return kParamErr; uint32_t n=handle_size(g,s,from), p=deref(g,from); if(n&&!valid(g,p,n)) return kParamErr; std::vector<uint8_t> b; if(n) b.assign(ptr(g,p),ptr(g,p)+n); int e=set_handle_size(g,s,to,n); if(!e&&n) std::memcpy(ptr(g,deref(g,to)),b.data(),n); return e; }
}
CLASSIX_TOOLBOX(RegisterComponent) { if(!state->r4) { state->r3=0; return; } state->r3=registerComponent(globals,state,state->r3,state->r4,state->r6,state->r7,state->r8); }
CLASSIX_TOOLBOX(RegisterComponentResource) {
  uint32_t h=state->r3, p=deref(globals,h); if(!valid(globals,p,44) || handle_size(globals,state,h)<44) { state->r3=0; return; }
  uint32_t codeType=r32(globals,p+20); int16_t codeId=s16(globals,p+24); uint32_t handles[3]{};
  for(int n=0;n<3;++n) { uint32_t pos=p+26+n*6, type=r32(globals,pos); if(type) handles[n]=call(InterfaceLib_GetResource,globals,state,{type,r16(globals,pos+4)}); }
  uint32_t id=registerComponent(globals,state,p,0,handles[0],handles[1],handles[2]);
  if(auto c=component(globals,id)) {
    c->resourceFile=static_cast<int16_t>(call(InterfaceLib_HomeResFile,globals,state,{h})); c->resourceType=codeType; c->resourceId=codeId;
    if(codeType) {
      uint32_t code=call(InterfaceLib_GetResource,globals,state,{codeType,static_cast<uint16_t>(codeId)}), data=deref(globals,code);
      uint32_t length=code?handle_size(globals,state,code):0;
      if(length>=8 && valid(globals,data,length) && r32(globals,data)==0x4a6f7921 && r32(globals,data+4)==0x70656666) {
        Scratch outputs(globals,8); uint32_t rc=call(InterfaceLib_GetMemFragment,globals,state,{data,length,0,1,outputs.address(),outputs.address()+4,0});
        if(!rc) { c=component(globals,id); if(c) { c->connection=r32(globals,outputs.address()); c->entry=r32(globals,outputs.address()+4); c->codeHandle=code; } }
      }
    }
  }
  state->r3=id;
}
CLASSIX_TOOLBOX(RegisterComponentResourceFile) {
  uint32_t file=state->r3, flags=state->r4, previous=call(InterfaceLib_CurResFile,globals,state,{}); call(InterfaceLib_UseResFile,globals,state,{file});
  uint32_t count=call(InterfaceLib_Count1Resources,globals,state,{0x74686e67}), registered=0;
  for(uint32_t n=1;n<=count && n<=32767;++n) { uint32_t h=call(InterfaceLib_Get1IndResource,globals,state,{0x74686e67,n}); if(h && call(InterfaceLib_RegisterComponentResource,globals,state,{h,flags})) ++registered; }
  call(InterfaceLib_UseResFile,globals,state,{previous}); state->r3=registered;
}
CLASSIX_TOOLBOX(FindNextComponent) { state->r3=findComponent(globals,state->r3,state->r4); }
CLASSIX_TOOLBOX(CountComponents) { uint32_t d=state->r3; state->r3=std::count_if(registries[globals].components.begin(),registries[globals].components.end(),[&](const Component& c){return matches(globals,c,d);}); }
CLASSIX_TOOLBOX(CountComponentInstances) { uint32_t c=state->r3; state->r3=std::count_if(registries[globals].instances.begin(),registries[globals].instances.end(),[&](const Instance& i){return i.component==c;}); }
CLASSIX_TOOLBOX(GetComponentInfo) { Component* c=component(globals,state->r3); if(!c) return result(state,-3000); if(state->r4) { if(!valid(globals,state->r4,20)) return result(state,kParamErr); w32(globals,state->r4,c->type); w32(globals,state->r4+4,c->subtype); w32(globals,state->r4+8,c->manufacturer); w32(globals,state->r4+12,c->flags); w32(globals,state->r4+16,c->mask); } int e=copyHandle(globals,state,c->name,state->r5); if(!e) e=copyHandle(globals,state,c->info,state->r6); if(!e) e=copyHandle(globals,state,c->icon,state->r7); result(state,e); }
CLASSIX_TOOLBOX(OpenComponent) { state->r3=openComponent(globals,state,state->r3); }
CLASSIX_TOOLBOX(OpenAComponent) { if(!valid(globals,state->r4,4)) return result(state,kParamErr); uint32_t ci=openComponent(globals,state,state->r3); w32(globals,state->r4,ci); result(state,ci?0:-3000); }
CLASSIX_TOOLBOX(OpenDefaultComponent) { uint32_t c=findDefault(globals,state,state->r3,state->r4); state->r3=openComponent(globals,state,c); }
CLASSIX_TOOLBOX(OpenADefaultComponent) { if(!valid(globals,state->r5,4)) return result(state,kParamErr); uint32_t c=findDefault(globals,state,state->r3,state->r4), ci=openComponent(globals,state,c); w32(globals,state->r5,ci); result(state,ci?0:-2005); }
CLASSIX_TOOLBOX(CloseComponent) { uint32_t id=state->r3; if(!instance(globals,id)) return result(state,-3000); uint32_t rc=invokeComponent(globals,state,id,-2,{id}); auto& is=registries[globals].instances; is.erase(std::remove_if(is.begin(),is.end(),[&](const Instance& i){return i.id==id;}),is.end()); call(InterfaceLib_DisposePtr,globals,state,{id}); state->r3=rc; }
CLASSIX_TOOLBOX(UnregisterComponent) { uint32_t id=state->r3; auto& r=registries[globals]; auto i=std::find_if(r.components.begin(),r.components.end(),[&](const Component& c){return c.id==id;}); if(i==r.components.end()) return result(state,-3000); if(std::any_of(r.instances.begin(),r.instances.end(),[&](const Instance& x){return x.component==id;})) return result(state,-3001); uint32_t conn=i->connection; r.components.erase(i); ++r.seed; if(conn) { Scratch p(globals,4); w32(globals,p.address(),conn); call(InterfaceLib_CloseConnection,globals,state,{p.address()}); } call(InterfaceLib_DisposePtr,globals,state,{id}); result(state,0); }
CLASSIX_TOOLBOX(GetComponentListModSeed) { state->r3=registries[globals].seed; }
CLASSIX_TOOLBOX(GetComponentTypeModSeed) { state->r3=registries[globals].seed; }
CLASSIX_TOOLBOX(GetComponentRefcon) { auto c=component(globals,state->r3); state->r3=c?c->refcon:0; }
CLASSIX_TOOLBOX(SetComponentRefcon) { if(auto c=component(globals,state->r3)) c->refcon=state->r4; }
#define INSTANCE_GET(name,field) CLASSIX_TOOLBOX(name) { auto i=instance(globals,state->r3); state->r3=i?i->field:0; }
#define INSTANCE_SET(name,field) CLASSIX_TOOLBOX(name) { if(auto i=instance(globals,state->r3)) i->field=state->r4; }
INSTANCE_GET(GetComponentInstanceStorage,storage)
INSTANCE_GET(GetComponentInstanceA5,a5)
INSTANCE_GET(GetComponentInstanceError,error)
INSTANCE_SET(SetComponentInstanceStorage,storage)
INSTANCE_SET(SetComponentInstanceA5,a5)
INSTANCE_SET(SetComponentInstanceError,error)
CLASSIX_TOOLBOX(CaptureComponent) { auto c=component(globals,state->r3); if(!c||!component(globals,state->r4)) { state->r3=0; return; } uint32_t id=c->id; c->capture=state->r4; state->r3=id; }
CLASSIX_TOOLBOX(UncaptureComponent) { auto c=component(globals,state->r3); if(!c) return result(state,-3000); c->capture=0; result(state,0); }
CLASSIX_TOOLBOX(ResolveComponentAlias) { auto c=component(globals,state->r3); state->r3=c?(c->capture?c->capture:c->id):0; }
CLASSIX_TOOLBOX(SetDefaultComponent) { result(state,component(globals,state->r3)?0:-3000); }
CLASSIX_TOOLBOX(ComponentSetTarget) { auto i=instance(globals,state->r3); if(!i||!instance(globals,state->r4)) return result(state,-3000); i->target=state->r4; state->r3=invokeComponent(globals,state,state->r3,-6,{state->r4}); }
#define COMPONENT_CALL0(name,selector) CLASSIX_TOOLBOX(name) { state->r3=invokeComponent(globals,state,state->r3,selector,{}); }
#define COMPONENT_CALL1(name,selector) CLASSIX_TOOLBOX(name) { state->r3=invokeComponent(globals,state,state->r3,selector,{state->r4}); }
COMPONENT_CALL1(CallComponentOpen,-1)
COMPONENT_CALL1(CallComponentClose,-2)
COMPONENT_CALL0(CallComponentRegister,-5)
COMPONENT_CALL0(CallComponentVersion,-4)
COMPONENT_CALL1(CallComponentCanDo,-3)
COMPONENT_CALL1(CallComponentTarget,-6)
COMPONENT_CALL0(CallComponentUnregister,-7)
COMPONENT_CALL1(ComponentFunctionImplemented,-3)
COMPONENT_CALL0(GetComponentVersion,-4)
CLASSIX_TOOLBOX(CallComponentGetMPWorkFunction) { state->r3=invokeComponent(globals,state,state->r3,-8,{state->r4,state->r5}); }
CLASSIX_TOOLBOX(CallComponentGetPublicResource) { state->r3=invokeComponent(globals,state,state->r3,-10,{state->r4,state->r5,state->r6}); }
CLASSIX_TOOLBOX(CallComponentFunction) { if(!valid(globals,state->r3,4)||!state->r4) return result(state,kParamErr); state->r3=classix_toolbox_call_guest(globals,state,state->r4,0x000003f0,{state->r3,0}); }
CLASSIX_TOOLBOX(CallComponentFunctionWithStorage) { if(!valid(globals,state->r4,4)||!state->r5) return result(state,kParamErr); state->r3=classix_toolbox_call_guest(globals,state,state->r5,0x000003f0,{state->r4,state->r3}); }
CLASSIX_TOOLBOX(CallComponentFunctionWithStorageProcInfo) { if(!valid(globals,state->r4,4)||!state->r5) return result(state,kParamErr); state->r3=classix_toolbox_call_guest(globals,state,state->r5,state->r6,{state->r4,state->r3}); }
CLASSIX_TOOLBOX(DelegateComponentCall) { uint32_t p=state->r3; auto i=instance(globals,state->r4); if(!i||!valid(globals,p,4)) return result(state,-3000); auto c=component(globals,i->component); if(!c) return result(state,-3000); state->r3=classix_toolbox_call_guest(globals,state,c->entry,0x000003f0,{p,i->storage}); }
CLASSIX_TOOLBOX(GetComponentResource) {
  auto c=component(globals,state->r3); if(!c) return result(state,-3000); if(!valid(globals,state->r6,4)) return result(state,kParamErr);
  int16_t file=c->resourceFile; uint32_t old=call(InterfaceLib_CurResFile,globals,state,{}); if(file>=0) call(InterfaceLib_UseResFile,globals,state,{static_cast<uint16_t>(file)});
  uint32_t source=call(InterfaceLib_GetResource,globals,state,{state->r4,state->r5}); if(file>=0) call(InterfaceLib_UseResFile,globals,state,{old});
  if(!source) { w32(globals,state->r6,0); return result(state,kResNotFound); }
  uint32_t n=handle_size(globals,state,source), data=deref(globals,source); if(n&&!valid(globals,data,n)) return result(state,kResNotFound);
  uint32_t h=handle_from_bytes(globals,state,n?ptr(globals,data):nullptr,n); w32(globals,state->r6,h); result(state,h?0:kMemFullErr);
}
CLASSIX_TOOLBOX(GetComponentPublicResource) { state->r3=call(InterfaceLib_GetComponentResource,globals,state,{state->r3,state->r4,state->r5,state->r6}); }
CLASSIX_TOOLBOX(GetComponentPublicResourceList) { result(state,kResNotFound); }
CLASSIX_TOOLBOX(GetComponentIconSuite) { if(state->r4&&valid(globals,state->r4,4)) w32(globals,state->r4,0); result(state,component(globals,state->r3)?kResNotFound:-3000); }
CLASSIX_TOOLBOX(GetComponentIndString) { if(state->r4&&valid(globals,state->r4)) w8(globals,state->r4,0); result(state,component(globals,state->r3)?kResNotFound:-3000); }
CLASSIX_TOOLBOX(GetComponentPublicIndString) { state->r3=call(InterfaceLib_GetComponentIndString,globals,state,{state->r3,state->r4,state->r5,state->r6}); }
CLASSIX_TOOLBOX(OpenComponentResFile) { auto c=component(globals,state->r3); result(state,!c?-3000:c->resourceFile<0?kResNotFound:c->resourceFile); }
CLASSIX_TOOLBOX(OpenAComponentResFile) { auto c=component(globals,state->r3); if(!valid(globals,state->r4,2)) return result(state,kParamErr); w16(globals,state->r4,c?c->resourceFile:0xffff); result(state,!c?-3000:c->resourceFile<0?kResNotFound:0); }
CLASSIX_TOOLBOX(CloseComponentResFile) { result(state,0); }
