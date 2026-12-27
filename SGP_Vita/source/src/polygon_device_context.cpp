#include "sgn/polygon_device_context.hpp"
#include <limits>
#include <algorithm>
#include <new>
#include <utility>
#if defined(__VITA__)
#include "sgn/platform_mutex.hpp"
#include "gl/vita_draw_list.hpp"
#include <mutex>
#endif

namespace sgn {
#if defined(__VITA__)
namespace {
// A stream stays immutable until the last surface and the GL worker retire
// it. Spare capacity is bounded and returned on the next scene transition.
struct EventSpare {
    PlatformMutex mutex;
    std::array<std::unique_ptr<vita::DrawList>, 4> lists;
    std::size_t spare_bytes{};
    std::vector<PolygonDeviceCall> events;
};
EventSpare &event_spare() {
    static EventSpare spare;
    return spare;
}
void retire_list(vita::DrawList *ptr) noexcept {
    std::unique_ptr<vita::DrawList> list(ptr);
    const auto bytes = list->reserved();
    auto &pool = event_spare();
    std::lock_guard lock(pool.mutex);
    if (bytes > 6 * 1024 * 1024 - pool.spare_bytes) return;
    for (auto &slot : pool.lists)
        if (!slot) {
            pool.spare_bytes += bytes;
            slot = std::move(list);
            return;
        }
}
std::shared_ptr<vita::DrawList> acquire_list(std::size_t limit) {
    auto &pool = event_spare();
    std::unique_ptr<vita::DrawList> list;
    {
        std::lock_guard lock(pool.mutex);
        for (auto &slot : pool.lists)
            if (slot) {
                pool.spare_bytes -= slot->reserved();
                list = std::move(slot);
                break;
            }
    }
    if (!list) list = std::make_unique<vita::DrawList>();
    list->reset(limit);
    return {list.release(), retire_list};
}
struct VitaDeviceFrame final : CapturedPolygonDeviceFrame {
    ~VitaDeviceFrame() {
        if (events.capacity() < 4096 || events.capacity() > 30000) return;
        events.clear();
        auto &spare = event_spare();
        std::lock_guard lock(spare.mutex);
        if (spare.events.capacity() < events.capacity()) spare.events.swap(events);
    }
};
} // namespace
std::size_t release_vita_idle_device_events() {
    std::vector<PolygonDeviceCall> retired;
    std::array<std::unique_ptr<vita::DrawList>, 4> lists;
    std::size_t bytes;
    auto &spare = event_spare();
    {
        std::lock_guard lock(spare.mutex);
        spare.events.swap(retired);
        spare.lists.swap(lists);
        bytes = std::exchange(spare.spare_bytes, 0);
    }
    return bytes + retired.capacity() * sizeof(PolygonDeviceCall);
}
#endif
struct PolygonDeviceContext::Impl {
    bool native_enabled{};
    struct Capture {
        PolygonDeviceSnapshot initial;
        std::optional<PolygonCommandCapture> commands;
#if defined(__VITA__)
        std::shared_ptr<vita::DrawList> native;
        std::uint64_t source_tick{}, resource_epoch{};
#endif
        std::size_t command_count() const noexcept {
#if defined(__VITA__)
            if (native) return native->commands;
#endif
            return commands->command_count();
        }
        std::size_t payload_bytes() const noexcept {
#if defined(__VITA__)
            if (native) return native->payload();
#endif
            return commands->payload_bytes();
        }
        std::size_t event_count() const noexcept {
#if defined(__VITA__)
            if (native) return native->calls;
#endif
            return events.size();
        }
        PolygonDeviceCaptureLimits limits;
        std::vector<PolygonDeviceCall> events;
        bool poisoned{};
        std::uint64_t refused{};
        std::uint64_t unlogged{};
        std::optional<PolygonDeviceCall> first_refusal,last_refusal;
        Capture(PolygonDeviceSnapshot s,std::uint64_t tick,std::uint64_t epoch,PolygonDeviceCaptureLimits l,bool use_native):
            initial(std::move(s)),limits(l){
            if(l.events==0)throw FormatError("device capture requires an event budget");
#if defined(__VITA__)
            if (use_native) {
                native = acquire_list(l.polygon.payload_bytes);
                source_tick = tick;
                resource_epoch = epoch;
                return;
            }
            auto &spare = event_spare();
            {
                std::lock_guard lock(spare.mutex);
                if (spare.events.capacity() == l.events) spare.events.swap(events);
            }
#endif
            commands.emplace(tick,epoch,l.polygon);
            events.reserve(l.events);
        }
    };
    PolygonDeviceIdentityRef identity=std::make_shared<const PolygonDeviceIdentity>();
    PolygonDeviceSnapshot state;
    std::optional<PolygonDeviceCall> last;
    std::unique_ptr<Capture> capture;
    Impl(PolygonDeviceState polygon,PolygonDeviceLightState light):state{std::move(polygon),std::move(light),false,0}{}
    bool event_space() const noexcept{return !capture||capture->event_count()<capture->limits.events;}
    bool command_space(std::size_t bytes) const noexcept {
        if(!capture)return true;
        const auto used=capture->payload_bytes();
        return event_space()&&capture->command_count()<capture->limits.polygon.commands&&
            used<=capture->limits.polygon.payload_bytes&&bytes<=capture->limits.polygon.payload_bytes-used;
    }
    std::uint32_t finish(PolygonDeviceOperation op,std::array<std::uint32_t,3> args,std::uint32_t hr,
        PolygonDeviceRejection why=PolygonDeviceRejection::none,std::optional<std::size_t> command={},
        std::optional<PolygonDeviceTransform> transform={}) noexcept {
#if defined(__VITA__)
        // Native frames need only the last operation for synchronous error
        // queries. Keep refusal accounting without a second event stream.
        if (capture && capture->native) {
            last.emplace(++state.operation_sequence,op,args,hr,hr==ok,why,command,std::move(transform));
            if (hr != ok) {
                capture->poisoned = true;
                ++capture->refused;
                if (!capture->first_refusal) capture->first_refusal = last;
                capture->last_refusal = last;
            }
            if (event_space()) ++capture->native->calls;
            else ++capture->unlogged;
            return hr;
        }
#endif
        // Accepted calls already have stable storage until this capture is sealed or discarded.
        if (capture && hr == ok && event_space()) {
            capture->events.emplace_back(++state.operation_sequence, op, args, hr, true, why, command,
                                         std::move(transform));
            return hr;
        }
        PolygonDeviceCall call{++state.operation_sequence,op,args,hr,hr==ok,why,command,std::move(transform)};last=call;
        if(capture){
            if(hr!=ok){capture->poisoned=true;++capture->refused;if(!capture->first_refusal)capture->first_refusal=call;capture->last_refusal=call;}
            if(event_space())capture->events.push_back(call); // Capacity was reserved before capture publication.
            else ++capture->unlogged;
        }
        return hr;
    }
#if defined(__VITA__)
    // command_space already reserved an event. Update just the observable
    // fields of the latest accepted call, leaving matrix storage untouched.
    std::uint32_t commit_native(PolygonDeviceOperation op, const std::array<std::uint32_t,3> &args) noexcept {
        auto &list = *capture->native;
        auto &call = last ? *last : last.emplace();
        call.sequence = ++state.operation_sequence;
        call.operation = op;
        call.arguments = args;
        call.hresult = ok;
        call.cpu_accepted = true;
        call.rejection = PolygonDeviceRejection::none;
        call.polygon_command = list.commands++;
        call.transform_value.reset();
        ++list.calls;
        return ok;
    }
#endif
    template<class Record,class Apply>
    std::uint32_t command(PolygonDeviceOperation op,std::array<std::uint32_t,3> args,std::size_t bytes,Record record,Apply apply){
        if(!command_space(bytes))return finish(op,args,out_of_memory,PolygonDeviceRejection::capacity);
        std::optional<std::size_t> index;
        if(capture){
            index=capture->command_count();
#if defined(__VITA__)
            if (auto *list = capture->native.get()) {
                const auto &s = state.polygon;
                if (op == PolygonDeviceOperation::render_state)
                    list->dirty |= s.render[args[0]] != args[1];
                else if (op == PolygonDeviceOperation::texture_stage_state)
                    list->dirty |= s.stage[args[0]][args[1]] != args[2];
                else if (op == PolygonDeviceOperation::texture)
                    list->dirty |= bool(s.texture[args[0]].value_or(0)) != bool(args[1]);
                apply();
                return commit_native(op,args);
            }
#endif
            try{record(*capture->commands);}
            catch(const std::bad_alloc&){return finish(op,args,out_of_memory,PolygonDeviceRejection::allocation);}
            catch(const FormatError&){return finish(op,args,invalid_argument,PolygonDeviceRejection::draw_layout);}
        }
        apply();return finish(op,args,ok,PolygonDeviceRejection::none,index);
    }
    std::uint32_t draw(PolygonDeviceOperation op,std::uint32_t type,std::uint32_t fvf,
        std::span<const retail::PolygonSubmissionVertex> vertices,std::span<const std::uint16_t> indices,
        std::uint32_t flags,const retail::ViewportState& viewport,bool indexed){
        const std::array args{type,fvf,flags};
        if(!capture)return finish(op,args,invalid_order,PolygonDeviceRejection::missing_capture);
        if(!state.scene_open)return finish(op,args,invalid_order,PolygonDeviceRejection::scene_order);
        //432F60 records nonindexed fans with0..8 corners, including empty
        //and degenerate calls. Preserve that CPU payload without triangulation.
        //431830 emits8 vertices;431F10 emits2. Retain both qualified line
        //payloads. Other type2 extents remain outside the source subset.
        const bool layout=indexed
            ?type==4u&&vertices.size()>=3&&indices.size()>=3&&indices.size()%3==0
            :(type==5u&&vertices.size()>=3)||(type==6u&&vertices.size()<=8)||
             (type==2u&&(vertices.size()==2||vertices.size()==8));
        if(fvf!=0x2c4||!layout)
            return finish(op,args,invalid_argument,PolygonDeviceRejection::draw_layout);
        for(auto i:indices)if(i>=vertices.size())return finish(op,args,invalid_argument,PolygonDeviceRejection::draw_index);
        constexpr auto maximum=(std::numeric_limits<std::size_t>::max)();
        if(vertices.size()>maximum/sizeof(retail::PolygonSubmissionVertex)||indices.size()>maximum/sizeof(std::uint16_t))
            return finish(op,args,out_of_memory,PolygonDeviceRejection::capacity);
        const auto vertex_bytes=vertices.size_bytes(),index_bytes=indices.size_bytes();
        if(vertex_bytes>maximum-index_bytes)return finish(op,args,out_of_memory,PolygonDeviceRejection::capacity);
#if defined(__VITA__)
        if (auto *list = capture->native.get()) {
            if (!command_space(vertex_bytes+index_bytes))
                return finish(op,args,out_of_memory,PolygonDeviceRejection::capacity);
            try {
                if (!vertices.empty()) std::copy(vertices.begin(),vertices.end(),list->vertices(0,vertices.size()));
                if (!indices.empty()) std::copy(indices.begin(),indices.end(),list->indices(0,indices.size()));
                list->commit(state.polygon,type,flags,vertices.size(),indices.size(),viewport);
            } catch (const std::bad_alloc &) {
                return finish(op,args,out_of_memory,PolygonDeviceRejection::allocation);
            } catch (const std::length_error &) {
                return finish(op,args,out_of_memory,PolygonDeviceRejection::capacity);
            } catch (const std::runtime_error &) {
                return finish(op,args,invalid_argument,PolygonDeviceRejection::draw_layout);
            }
            return commit_native(op,args);
        }
#endif
        // NEW R19: the loop above proved every index < vertices.size(); the
        // capture skips only that identical predicate (all other guards stay).
        return command(op,args,vertex_bytes+index_bytes,[&](PolygonCommandCapture& c){
            c.append_prevalidated_draw(type,fvf,vertices,indexed?indices:std::span<const std::uint16_t>{},indexed,flags,viewport);
        },[]{});
    }
};
PolygonDeviceContext::PolygonDeviceContext(PolygonDeviceState state,PolygonDeviceLightState light):impl_(std::make_unique<Impl>(std::move(state),std::move(light))){}
PolygonDeviceContext::~PolygonDeviceContext()=default;
PolygonDeviceIdentityRef PolygonDeviceContext::identity() const noexcept{return impl_->identity;}
PolygonDeviceSnapshot PolygonDeviceContext::snapshot() const noexcept{return impl_->state;}
std::optional<PolygonDeviceCall> PolygonDeviceContext::last_call() const noexcept {
    const auto &capture = impl_->capture;
    if (capture && !capture->events.empty() && capture->events.back().sequence == impl_->state.operation_sequence)
        return capture->events.back();
    return impl_->last; // Includes a refusal that exceeded the capture's event budget.
}
bool PolygonDeviceContext::capturing() const noexcept{return bool(impl_->capture);}
std::optional<PolygonDeviceCaptureStatus> PolygonDeviceContext::capture_status() const noexcept{
    if(!impl_->capture)return {};
    const auto& c=*impl_->capture;
    return PolygonDeviceCaptureStatus{c.poisoned,c.command_count(),c.payload_bytes(),c.event_count(),c.refused,c.unlogged,c.first_refusal,c.last_refusal};
}
void PolygonDeviceContext::begin_capture(std::uint64_t tick,std::uint64_t epoch,PolygonDeviceCaptureLimits limits){
    if(impl_->capture)throw FormatError("device capture is already active");
    auto next=std::make_unique<Impl::Capture>(impl_->state,tick,epoch,limits,impl_->native_enabled);impl_->capture=std::move(next);
}
ImmutablePolygonDeviceFrame PolygonDeviceContext::seal_capture(){
    if(!impl_->capture)throw FormatError("device capture is not active");
    if(impl_->capture->poisoned)throw FormatError("device capture contains refused CPU calls; inspect and discard it before recovery");
#if defined(__VITA__)
    auto frame=std::make_shared<VitaDeviceFrame>();
#else
    auto frame=std::make_shared<CapturedPolygonDeviceFrame>();
#endif
    auto& c=*impl_->capture;
    frame->device=impl_->identity;frame->initial=c.initial;frame->final=impl_->state;
#if defined(__VITA__)
    if (c.native) {
        auto buffer = std::make_shared<CapturedPolygonFrame>();
        buffer->source_tick = c.source_tick;
        buffer->resource_epoch = c.resource_epoch;
        buffer->payload_bytes = c.native->payload();
        buffer->native = std::move(c.native);
        frame->polygon_commands = std::move(buffer);
        impl_->capture.reset();
        return frame;
    }
#endif
    // Allocate the wrapper first. If the inner seal allocation fails, capture
    // remains active and its accepted prefix is available for another attempt.
    // Replacing a texture can seal several segments inside one open scene.
    // Retaining the full event budget for each segment exhausts the Vita heap.
    // Copy the accepted prefix before sealing so allocation failure is retryable.
    const bool compact = impl_->state.scene_open && c.events.size() < c.events.capacity() / 2;
    if (compact)
        frame->events.assign(c.events.begin(), c.events.end());
    frame->polygon_commands = c.commands->seal();
    impl_->last = last_call();
    if (!compact)
        frame->events = std::move(c.events);
    impl_->capture.reset();return frame;
}
void PolygonDeviceContext::insert_gpu_command(std::shared_ptr<const PolygonGpuCommand> command,std::optional<PolygonGpuDrawRequest> draw){
    // NEW R19 host GPU insertion: no source event, sequence or HRESULT.
    if(!impl_->capture||!impl_->state.scene_open)throw FormatError("GPU insertion requires an active capture inside an open scene");
    if (!impl_->capture->commands) throw FormatError("Unexpected desktop GPU command in a Vita list");
    impl_->capture->commands->insert_gpu_command(std::move(command),std::move(draw));
}
#if defined(__VITA__)
void PolygonDeviceContext::use_vita_lists(bool enabled) {
    if (impl_->capture) throw FormatError("Cannot change renderer during a frame");
    impl_->native_enabled = enabled;
}
vita::DrawList *PolygonDeviceContext::vita_list() noexcept {
    return impl_->capture ? impl_->capture->native.get() : nullptr;
}
void PolygonDeviceContext::submit_vita_world(std::size_t vertices, std::size_t indices, bool strip,
                                            const retail::ViewportState &view) {
    auto *list = vita_list();
    auto &p = *impl_;
    const unsigned primitive = strip ? 5 : 4;
    const auto op = strip ? PolygonDeviceOperation::draw : PolygonDeviceOperation::draw_indexed;
    const std::array args{primitive,0x2c4u,0x1cu};
    const auto reject = [&](std::uint32_t hr, PolygonDeviceRejection why) { p.finish(op,args,hr,why); };
    if (!list) return reject(invalid_order,PolygonDeviceRejection::missing_capture);
    if (!p.state.scene_open) return reject(invalid_order,PolygonDeviceRejection::scene_order);
    if (vertices < 3 || vertices > 65536 || (strip ? indices != 0 : (indices < 3 || indices % 3 != 0)))
        return reject(invalid_argument,PolygonDeviceRejection::draw_layout);
    if (indices > list->limit/2 || !p.command_space(vertices*sizeof(vita::StreamVertex)+indices*2))
        return reject(out_of_memory,PolygonDeviceRejection::capacity);
    try {
        list->commit(p.state.polygon,primitive,0x1c,vertices,indices,view);
    } catch (const std::bad_alloc &) {
        return reject(out_of_memory,PolygonDeviceRejection::allocation);
    } catch (const std::length_error &) {
        return reject(out_of_memory,PolygonDeviceRejection::capacity);
    } catch (const std::runtime_error &) {
        return reject(invalid_argument,PolygonDeviceRejection::draw_layout);
    }
    ++list->world_batches;
    p.commit_native(op,args);
}
#endif
void PolygonDeviceContext::discard_capture(){
    if(!impl_->capture)throw FormatError("device capture is not active");
    impl_->last = last_call();
    impl_->capture.reset();
}
std::uint32_t PolygonDeviceContext::begin_scene(){
    using Op=PolygonDeviceOperation;auto& p=*impl_;
    if(p.state.scene_open)return p.finish(Op::begin_scene,{},invalid_order,PolygonDeviceRejection::scene_order);
    if(!p.event_space())return p.finish(Op::begin_scene,{},out_of_memory,PolygonDeviceRejection::capacity);
    p.state.scene_open=true;return p.finish(Op::begin_scene,{},ok);
}
std::uint32_t PolygonDeviceContext::end_scene(){
    using Op=PolygonDeviceOperation;auto& p=*impl_;
    if(!p.state.scene_open)return p.finish(Op::end_scene,{},invalid_order,PolygonDeviceRejection::scene_order);
    if(!p.event_space())return p.finish(Op::end_scene,{},out_of_memory,PolygonDeviceRejection::capacity);
    p.state.scene_open=false;return p.finish(Op::end_scene,{},ok);
}
std::uint32_t PolygonDeviceContext::set_render_state(std::uint32_t state,std::uint32_t value){
    const auto op=PolygonDeviceOperation::render_state;const std::array args{state,value,0u};auto& p=*impl_;
    if(state>=p.state.polygon.render.size())return p.finish(op,args,invalid_argument,PolygonDeviceRejection::selector);
    return p.command(op,args,0,[&](PolygonCommandCapture& c){c.set_render_state(state,value);},[&]{p.state.polygon.render[state]=value;});
}
std::uint32_t PolygonDeviceContext::set_light_state(std::uint32_t state,std::uint32_t value){
    const auto op=PolygonDeviceOperation::light_state;const std::array args{state,value,0u};auto& p=*impl_;
    if(state>=p.state.light.size())return p.finish(op,args,invalid_argument,PolygonDeviceRejection::selector);
    if(!p.event_space())return p.finish(op,args,out_of_memory,PolygonDeviceRejection::capacity);
    p.state.light[state]=value;return p.finish(op,args,ok);
}
std::uint32_t PolygonDeviceContext::set_transform_represented(std::uint32_t slot,std::span<const std::uint32_t,16> words){
    const auto op=PolygonDeviceOperation::transform;const std::array args{slot,1u,0u};auto& p=*impl_;
    if(slot<1||slot>3)return p.finish(op,args,invalid_argument,PolygonDeviceRejection::selector);
    if(!p.event_space())return p.finish(op,args,out_of_memory,PolygonDeviceRejection::capacity);
    std::array<std::uint32_t,16> coefficients;std::copy(words.begin(),words.end(),coefficients.begin());
    PolygonDeviceTransform value{coefficients};p.state.transforms[slot-1]=value;
    return p.finish(op,args,ok,PolygonDeviceRejection::none,{},value);
}
std::uint32_t PolygonDeviceContext::set_transform_uninitialized_source_stack(std::uint32_t slot){
    const auto op=PolygonDeviceOperation::transform;const std::array args{slot,2u,0x431420u};auto& p=*impl_;
    if(slot!=3)return p.finish(op,args,invalid_argument,PolygonDeviceRejection::selector);
    if(!p.event_space())return p.finish(op,args,out_of_memory,PolygonDeviceRejection::capacity);
    PolygonDeviceTransform value{PolygonSourceUninitializedTransform{}};p.state.transforms[slot-1]=value;
    return p.finish(op,args,ok,PolygonDeviceRejection::none,{},value);
}
std::uint32_t PolygonDeviceContext::set_texture(std::uint32_t stage,std::uint32_t token){
    const auto op=PolygonDeviceOperation::texture;const std::array args{stage,token,0u};auto& p=*impl_;
    if(stage>=p.state.polygon.texture.size())return p.finish(op,args,invalid_argument,PolygonDeviceRejection::selector);
    return p.command(op,args,0,[&](PolygonCommandCapture& c){c.set_texture(stage,token);},[&]{p.state.polygon.texture[stage]=token;});
}
std::uint32_t PolygonDeviceContext::set_texture_stage_state(std::uint32_t stage,std::uint32_t state,std::uint32_t value){
    const auto op=PolygonDeviceOperation::texture_stage_state;const std::array args{stage,state,value};auto& p=*impl_;
    if(stage>=p.state.polygon.stage.size()||state>=p.state.polygon.stage[stage].size())return p.finish(op,args,invalid_argument,PolygonDeviceRejection::selector);
    return p.command(op,args,0,[&](PolygonCommandCapture& c){c.set_texture_stage_state(stage,state,value);},[&]{p.state.polygon.stage[stage][state]=value;});
}
std::uint32_t PolygonDeviceContext::draw_indexed(std::uint32_t type,std::uint32_t fvf,std::span<const retail::PolygonSubmissionVertex> vertices,
    std::span<const std::uint16_t> indices,std::uint32_t flags,const retail::ViewportState& viewport){
    return impl_->draw(PolygonDeviceOperation::draw_indexed,type,fvf,vertices,indices,flags,viewport,true);
}
std::uint32_t PolygonDeviceContext::draw(std::uint32_t type,std::uint32_t fvf,std::span<const retail::PolygonSubmissionVertex> vertices,
    std::uint32_t flags,const retail::ViewportState& viewport){return impl_->draw(PolygonDeviceOperation::draw,type,fvf,vertices,{},flags,viewport,false);}
std::uint32_t PolygonDeviceSurface::set_color_key(std::uint32_t flags,std::span<const std::uint32_t,2> values){
    key_=PolygonDeviceSurfaceKey{flags,{values[0],values[1]}};return PolygonDeviceContext::ok;
}
}
