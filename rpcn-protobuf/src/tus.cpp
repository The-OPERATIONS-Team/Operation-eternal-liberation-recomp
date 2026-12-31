#include "rpcn_proto.h"
#include "np2_structs.pb.h"
#include <array>

namespace {
RpcnProtoBytes view(const std::string& s)
{
    return {reinterpret_cast<const uint8_t*>(s.data()), static_cast<uint32_t>(s.size())};
}

bool npid(RpcnProtoBytes id)
{
    if (!id.data || !id.size || id.size > 16) return false;
    for (uint32_t i = 0; i < id.size; ++i) {
        const auto c = id.data[i];
        if (!(('a' <= c && c <= 'z') || ('A' <= c && c <= 'Z') ||
              ('0' <= c && c <= '9') || c == '_' || c == '-')) return false;
    }
    return true;
}

template<class T>
void conditions(T& msg, const RpcnProtoTusRequest& in)
{
    if (in.has_date) msg.add_islastchangeddate(in.date);
    if (in.author.size)
        msg.set_islastchangedauthorid(reinterpret_cast<const char*>(in.author.data), in.author.size);
}

template<class T>
int32_t encode(T& msg, const RpcnProtoTusRequest& in, uint8_t* out, uint32_t capacity)
{
    msg.mutable_user()->set_npid(reinterpret_cast<const char*>(in.user.data), in.user.size);
    const auto n = msg.ByteSizeLong();
    if (n > capacity || n > RPCN_TUS_DATA_MAX + 512) return -1;
    return msg.SerializeToArray(out, static_cast<int>(n)) ? static_cast<int32_t>(n) : -1;
}

template<class T>
bool status(const T& src, RpcnProtoTusResult& dst)
{
    dst.owner = view(src.ownerid());
    dst.author = view(src.lastchangedauthorid());
    dst.timestamp = src.lastchangeddate();
    dst.present = src.hasdata();
    return npid(dst.owner) && (!dst.present || npid(dst.author));
}

bool variable(const np2_structs::TusVariable& src, RpcnProtoTusResult& dst)
{
    dst.value = src.variable();
    dst.old_value = src.oldvariable();
    return status(src, dst);
}
} // namespace

int32_t __cdecl encode_tus(uint32_t cmd, const RpcnProtoTusRequest* in,
                          uint8_t* out, uint32_t capacity) noexcept
{
    if (!in || !out || !npid(in->user) || !in->count || in->count > RPCN_TUS_SLOTS ||
        (in->author.size && !npid(in->author))) return -1;
    if (cmd != RPCN_TUS_GET_VARS && cmd != RPCN_TUS_SET_VARS && in->count != 1) return -1;
    for (uint32_t i = 0; i < in->count; ++i)
        if (in->slots[i] > INT32_MAX) return -1;
    try {
        switch (cmd) {
        case RPCN_TUS_GET_DATA: {
            np2_structs::TusGetDataRequest msg;
            msg.set_slotid(in->slots[0]);
            return encode(msg, *in, out, capacity);
        }
        case RPCN_TUS_GET_VARS: {
            np2_structs::TusGetMultiSlotVariableRequest msg;
            for (uint32_t i = 0; i < in->count; ++i) msg.add_slotidarray(in->slots[i]);
            return encode(msg, *in, out, capacity);
        }
        case RPCN_TUS_SET_DATA: {
            if (!in->data.data || !in->data.size || in->data.size > RPCN_TUS_DATA_MAX ||
                in->info.size > RPCN_TUS_INFO_MAX || (in->info.size && !in->info.data)) return -1;
            np2_structs::TusSetDataRequest msg;
            msg.set_slotid(in->slots[0]);
            msg.set_data(in->data.data, in->data.size);
            if (in->info.size) msg.set_info(in->info.data, in->info.size);
            conditions(msg, *in);
            return encode(msg, *in, out, capacity);
        }
        case RPCN_TUS_SET_VARS: {
            np2_structs::TusSetMultiSlotVariableRequest msg;
            for (uint32_t i = 0; i < in->count; ++i) {
                msg.add_slotidarray(in->slots[i]);
                msg.add_variablearray(in->values[i]);
            }
            return encode(msg, *in, out, capacity);
        }
        case RPCN_TUS_ADD: {
            np2_structs::TusAddAndGetVariableRequest msg;
            msg.set_slotid(in->slots[0]);
            msg.set_invariable(in->values[0]);
            conditions(msg, *in);
            return encode(msg, *in, out, capacity);
        }
        default: return -1;
        }
    } catch (...) {
        return -1;
    }
}

int32_t __cdecl decode_tus(uint32_t cmd, const uint8_t* data, uint32_t size,
                          uint32_t count, RpcnProtoTusSink sink, void* context) noexcept
{
    if (!data || !size || !count || count > RPCN_TUS_SLOTS || !sink ||
        size > (cmd == RPCN_TUS_GET_DATA ? RPCN_TUS_DATA_MAX + 512 : RPCN_TUS_SLOTS * 96) - 5)
        return 0;
    try {
        const int n = static_cast<int>(size);
        if (cmd == RPCN_TUS_GET_DATA) {
            np2_structs::TusData msg;
            RpcnProtoTusResult result{};
            if (count != 1 || !msg.ParseFromArray(data, n) || !status(msg.status(), result) ||
                msg.status().info().size() > RPCN_TUS_INFO_MAX || msg.data().size() > RPCN_TUS_DATA_MAX ||
                result.present != !msg.data().empty()) return 0;
            result.info = view(msg.status().info());
            result.data = view(msg.data());
            return sink(context, &result, 1);
        }
        if (cmd == RPCN_TUS_ADD) {
            np2_structs::TusVariable msg;
            RpcnProtoTusResult result{};
            if (count != 1 || !msg.ParseFromArray(data, n) || !variable(msg, result)) return 0;
            return sink(context, &result, 1);
        }
        if (cmd != RPCN_TUS_GET_VARS) return 0;
        np2_structs::TusVarResponse msg;
        if (!msg.ParseFromArray(data, n) || msg.vars_size() != static_cast<int>(count)) return 0;
        std::array<RpcnProtoTusResult, RPCN_TUS_SLOTS> vars{};
        for (uint32_t i = 0; i < count; ++i)
            if (!variable(msg.vars(i), vars[i])) return 0;
        return sink(context, vars.data(), count);
    } catch (...) {
        return 0;
    }
}
