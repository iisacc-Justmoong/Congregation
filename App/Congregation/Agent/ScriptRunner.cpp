#include "ScriptRunner.h"
#include <iiJson/Json.h>
#include <quickjs.h>
#include <algorithm>
#include <array>
#include <iterator>
#include <limits>
#include <memory>
#include <new>
#include <optional>
#include <variant>
#include <vector>

namespace congregation::native {
namespace {
using ii::json::Value;
std::optional<std::uint64_t> whole(const Value& value) {
    if (const auto* n=std::get_if<std::uint64_t>(&value.storage())) return *n;
    if (const auto* n=std::get_if<std::int64_t>(&value.storage());n && *n>=0) return std::uint64_t(*n);
    return {};
}
struct Context final {
    const ScriptRequest& request;
    std::size_t calls=0;
    // Retain each rejected promise until it is handled or execution ends;
    // tracking identities prevents a handler for one promise from masking a
    // different rejection. This storage is bounded by the caller's JSON limit.
    std::vector<JSValue> unhandled_rejections;
    bool rejection_tracking_failed=false;
};
int interrupt(JSRuntime*,void* data) {
    const auto& state=*static_cast<Context*>(data);
    try {return state.rejection_tracking_failed || (state.request.interrupted && state.request.interrupted());} catch (...) {return 1;}
}
void rejection(JSContext* context,JSValueConst promise,JSValueConst,bool handled,void* data) {
    auto& state=*static_cast<Context*>(data);
    try {
        const auto found=std::ranges::find_if(state.unhandled_rejections,[&](JSValueConst value) {
            return JS_VALUE_GET_PTR(value)==JS_VALUE_GET_PTR(promise);
        });
        if (handled) {
            if (found!=state.unhandled_rejections.end()) {
                const auto retained=*found;state.unhandled_rejections.erase(found);
                JS_FreeValue(context,retained);
            }
        } else if (found==state.unhandled_rejections.end()) {
            if (state.unhandled_rejections.size()>=state.request.limits.json_bytes/sizeof(JSValue)) {
                state.rejection_tracking_failed=true;return;
            }
            state.unhandled_rejections.push_back(promise);
            (void)JS_DupValue(context,promise);
        }
    } catch (...) {state.rejection_tracking_failed=true;}
}
// Unregister the C callback and release retained values before the context or
// runtime dies, including on every early-return and exception path.
struct RejectionCleanup final {
    Context& state;JSContext* context;JSRuntime* runtime;
    ~RejectionCleanup() {
        JS_SetHostPromiseRejectionTracker(runtime,nullptr,nullptr);
        for (const auto value:state.unhandled_rejections) JS_FreeValue(context,value);
    }
};
// Only explicit, single-document session commands are exposed. Operations
// opening paths, saving, printing, loading models, changing other workspaces,
// or accessing external files require separate host capabilities and are not
// silently inherited by a chosen script.
bool allowed(std::string_view name) {
    static constexpr std::string_view names[]{
        "state","select_layer","select_layers","select_layer_nodes","select_all_layers","deselect_layers",
        "select_linked_layers","select_layer_mask","select_rectangle","feather_selection","resize_selection",
        "border_selection","smooth_selection","grow_selection","similar_selection","adjust_image","auto_adjust",
        "clear_pixels","cut_pixels","raster_filter","sharpen","render_clouds","remove_matte","defringe_layer",
        "create_layer_mask","create_mask_from_transparency","apply_layer_mask","remove_layer_mask",
        "set_layer_mask_enabled","create_vector_mask","create_vector_mask_from_work_path","remove_vector_mask",
        "set_vector_mask_enabled","rasterize_vector_mask","set_clipping_mask","copy_layer_style",
        "paste_layer_style","clear_layer_style","rename_layer","arrange_layer","layout_layers",
        "link_layers","group_layers","ungroup_layers","ungroup_selected_groups","set_layer_nodes_visible","combine_shapes","merge_shape_components",
        "merge_down","merge_layers","merge_visible","flatten_image","crop_to_selection","reveal_all",
        "orient_canvas","rotate_canvas","transform_layers","translate_layers","rasterize_shape","rasterize_layer_content","text_layer","text_layer_info",
        "new_blank_video_layer","edit_video_frame","restore_video_frames","rasterize_video",
        "delete_empty_layers","flatten_layer_appearance","guides","new_layer_based_slice","clear_layer_slices",
        "layer_slice_layout","layer_css","layer_svg","measure_pixels","measurement_scale",
        "set_measurement_scale","set_pixel_aspect_ratio","undo","redo"};
    return std::ranges::find(names,name)!=std::end(names);
}
std::string js_text(JSContext* context,JSValueConst value) {
    std::size_t size=0;const char* bytes=JS_ToCStringLen(context,&size,value);
    if (!bytes) return {};
    std::string result(bytes,size);JS_FreeCString(context,bytes);return result;
}
std::string exception(JSContext* context) {
    const auto value=JS_GetException(context);auto text=js_text(context,value);JS_FreeValue(context,value);
    return text.empty() ? "The script raised an exception" : text;
}
JSValue call(JSContext* context,JSValueConst,int argc,JSValueConst* argv) {
    auto& state=*static_cast<Context*>(JS_GetContextOpaque(context));
    try {
        if (argc<1 || !JS_IsString(argv[0])) return JS_ThrowTypeError(context,"A document command name is required");
        const auto method=js_text(context,argv[0]);
        if (!allowed(method)) return JS_ThrowTypeError(context,"Document command is unavailable: %s",method.c_str());
        if (state.calls>=state.request.limits.maximum_calls) return JS_ThrowRangeError(context,"Script command budget exceeded");
        if (state.request.interrupted && state.request.interrupted()) return JS_ThrowInternalError(context,"Script canceled or timed out");
        ++state.calls;
        Value params(Value::Object{});
        if (argc>1 && !JS_IsUndefined(argv[1])) {
            const auto encoded=JS_JSONStringify(context,argv[1],JS_UNDEFINED,JS_UNDEFINED);
            if (JS_IsException(encoded)) return encoded;
            auto json=js_text(context,encoded);JS_FreeValue(context,encoded);
            if (json.empty() || json.size()>state.request.limits.json_bytes)
                return JS_ThrowRangeError(context,"Script command parameters exceed the JSON budget");
            auto parsed=ii::json::parse(json,{.input_bytes=state.request.limits.json_bytes,
                                              .output_bytes=state.request.limits.json_bytes});
            if (!parsed || !parsed->get<Value::Object>()) return JS_ThrowTypeError(context,"Command parameters must be a JSON object");
            params=std::move(*parsed);
        }
        const auto result=state.request.dispatch(Value(Value::Object{{"method",Value(method)},{"params",std::move(params)}}));
        const auto ok=result.find("ok");const auto boolean=ok ? ok->get().get<bool>() : std::unexpected(ii::json::ValueError{});
        if (!boolean || !boolean->get()) {
            const auto error=result.find("error");const auto message=error ? error->get().get<std::string>() : std::unexpected(ii::json::ValueError{});
            return JS_ThrowInternalError(context,"%s",message ? message->get().c_str() : "Document command failed");
        }
        const auto output=result.find("result");
        if (!output) return JS_ThrowInternalError(context,"Document command returned no result");
        auto json=ii::json::stringify(output->get(),{.input_bytes=state.request.limits.json_bytes,
                                                     .output_bytes=state.request.limits.json_bytes});
        if (!json) return JS_ThrowRangeError(context,"Document response exceeds the JSON budget");
        return JS_ParseJSON(context,json->data(),json->size(),"document response");
    } catch (const std::bad_alloc&) {return JS_ThrowOutOfMemory(context);}
      catch (const std::exception& error) {return JS_ThrowInternalError(context,"%s",error.what());}
      catch (...) {return JS_ThrowInternalError(context,"Document command failed");}
}
} // namespace

std::expected<ScriptLimits,std::string> parse_script_limits(std::string_view bytes) {
    try {
        if (bytes.empty() || bytes.size()>65536) return std::unexpected("Invalid script policy size");
        auto parsed=ii::json::parse(bytes,{.input_bytes=65536,.output_bytes=65536});
        const auto object=parsed ? parsed->get<Value::Object>() : std::unexpected(ii::json::ValueError{});
        if (!object || object->get().size()!=7) return std::unexpected("Invalid script policy");
        const auto get=[&](std::string_view name)->std::optional<std::uint64_t> {
            const auto value=parsed->find(name);return value ? whole(value->get()) : std::nullopt;
        };
        const auto version=get("version"),source=get("source_bytes"),heap=get("heap_bytes"),stack=get("stack_bytes"),
            json=get("json_bytes"),calls=get("maximum_calls"),timeout=get("timeout_milliseconds");
        if (!version || *version!=1 || !source || !heap || !stack || !json || !calls || !timeout ||
            !*source || !*heap || !*stack || !*json || !*calls || !*timeout ||
            *source>std::numeric_limits<std::size_t>::max() || *heap>std::numeric_limits<std::size_t>::max() ||
            *stack>std::numeric_limits<std::size_t>::max() || *json>std::numeric_limits<std::size_t>::max() ||
            *calls>std::numeric_limits<std::size_t>::max() || *timeout>24ULL*60*60*1000 ||
            *heap>1024ULL*1024*1024 || *stack>8ULL*1024*1024 || *json>64ULL*1024*1024)
            return std::unexpected("Invalid script policy limits");
        return ScriptLimits{std::size_t(*source),std::size_t(*heap),std::size_t(*stack),std::size_t(*json),
                            std::size_t(*calls),*timeout};
    } catch (const std::bad_alloc&) {return std::unexpected("Insufficient memory to read script policy");}
      catch (...) {return std::unexpected("Invalid script policy");}
}

std::expected<void,std::string> run_document_script(const ScriptRequest& request) {
    if (request.source.empty() || request.source.size()>request.limits.source_bytes || !request.limits.heap_bytes ||
        !request.limits.stack_bytes || !request.limits.json_bytes || !request.limits.maximum_calls || !request.dispatch)
        return std::unexpected("Invalid script source or work budget");
    try {
        Context state{request};
        std::unique_ptr<JSRuntime,decltype(&JS_FreeRuntime)> runtime(JS_NewRuntime(),JS_FreeRuntime);
        if (!runtime) return std::unexpected("Cannot allocate the JavaScript runtime");
        JS_SetMemoryLimit(runtime.get(),request.limits.heap_bytes);JS_SetMaxStackSize(runtime.get(),request.limits.stack_bytes);
        JS_SetInterruptHandler(runtime.get(),interrupt,&state);
        JS_SetHostPromiseRejectionTracker(runtime.get(),rejection,&state);JS_SetCanBlock(runtime.get(),false);
        std::unique_ptr<JSContext,decltype(&JS_FreeContext)> context(JS_NewContext(runtime.get()),JS_FreeContext);
        if (!context) return std::unexpected("Cannot allocate the JavaScript context");
        JS_SetContextOpaque(context.get(),&state);
        const RejectionCleanup cleanup{state,context.get(),runtime.get()};
        const auto global=JS_GetGlobalObject(context.get());
        const auto document=JS_NewObject(context.get());
        if (JS_IsException(global) || JS_IsException(document)) {
            JS_FreeValue(context.get(),document);JS_FreeValue(context.get(),global);
            return std::unexpected("Cannot initialize the script document API");
        }
        if (JS_SetPropertyStr(context.get(),document,"call",JS_NewCFunction(context.get(),call,"call",2))<0) {
            JS_FreeValue(context.get(),document);JS_FreeValue(context.get(),global);
            return std::unexpected(exception(context.get()));
        }
        if (JS_SetPropertyStr(context.get(),global,"document",document)<0) {
            JS_FreeValue(context.get(),global);return std::unexpected(exception(context.get()));
        }
        JS_FreeValue(context.get(),global);
        const auto name=std::string(request.filename.empty() ? "script.js" : request.filename);
        // QuickJS requires a trailing NUL even though input length is explicit;
        // the public request can instead borrow an arbitrary string_view.
        const auto source=std::string(request.source);
        const auto result=JS_Eval(context.get(),source.c_str(),source.size(),name.c_str(),JS_EVAL_TYPE_GLOBAL);
        if (JS_IsException(result)) {JS_FreeValue(context.get(),result);return std::unexpected(exception(context.get()));}
        JSContext* job_context=nullptr;
        while (JS_IsJobPending(runtime.get())) {
            if (request.interrupted && request.interrupted()) {JS_FreeValue(context.get(),result);return std::unexpected("Script canceled or timed out");}
            if (JS_ExecutePendingJob(runtime.get(),&job_context)<0) {
                JS_FreeValue(context.get(),result);return std::unexpected(exception(job_context ? job_context : context.get()));
            }
        }
        if (state.rejection_tracking_failed || !state.unhandled_rejections.empty() ||
            (JS_IsPromise(result) && JS_PromiseState(context.get(),result)!=JS_PROMISE_FULFILLED)) {
            JS_FreeValue(context.get(),result);return std::unexpected("The script left an unresolved or rejected promise");
        }
        JS_FreeValue(context.get(),result);
        if (request.interrupted && request.interrupted()) return std::unexpected("Script canceled or timed out");
        return {};
    } catch (const std::bad_alloc&) {return std::unexpected("Insufficient memory to execute the script");}
      catch (const std::exception& error) {return std::unexpected(error.what());}
}
} // namespace congregation::native
