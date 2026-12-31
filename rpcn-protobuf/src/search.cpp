#include "matching_wire.h"
#include <vector>

int32_t __cdecl encode_search(const RpcnProtoSearch* in, uint8_t* out, uint32_t capacity) noexcept
{
    if (!in || !out || in->int_count > RPCN_PROTO_ITEMS ||
        in->bin_count > RPCN_PROTO_ITEMS || in->id_count > RPCN_PROTO_ITEMS) return -1;
    try {
        np2_structs::SearchRoomRequest msg;
        msg.set_option(in->option);
        msg.set_worldid(in->world);
        msg.set_lobbyid(in->lobby);
        msg.set_rangefilter_startindex(in->start);
        msg.set_rangefilter_max(in->max_results);
        msg.set_flagfilter(in->flag_filter);
        msg.set_flagattr(in->flags);
        for (uint32_t i = 0; i < in->int_count; ++i) {
            const auto& attr = in->ints[i];
            auto* f = msg.add_intfilter();
            f->mutable_searchoperator()->set_value(attr.op);
            f->mutable_attr()->mutable_id()->set_value(attr.id);
            f->mutable_attr()->set_num(attr.value);
        }
        for (uint32_t i = 0; i < in->bin_count; ++i) {
            const auto& attr = in->bins[i];
            if (attr.bytes.size > RPCN_PROTO_BIN_MAX || (attr.bytes.size && !attr.bytes.data))
                return -1;
            auto* f = msg.add_binfilter();
            f->mutable_searchoperator()->set_value(attr.op);
            f->mutable_attr()->mutable_id()->set_value(attr.id);
            if (attr.bytes.size) f->mutable_attr()->set_data(attr.bytes.data, attr.bytes.size);
        }
        for (uint32_t i = 0; i < in->id_count; ++i)
            msg.add_attrid()->set_value(in->ids[i]);
        const auto n = msg.ByteSizeLong();
        if (n > capacity || n > RPCN_MATCH_REQUEST_MAX) return -1;
        return msg.SerializeToArray(out, static_cast<int>(n)) ? static_cast<int32_t>(n) : -1;
    } catch (...) {
        return -1;
    }
}

namespace {
using matching_wire::view;

bool fill_bins(const google::protobuf::RepeatedPtrField<np2_structs::BinAttr>& attrs,
               RpcnProtoBinAttr* out, uint32_t& count)
{
    if (attrs.size() > RPCN_PROTO_ITEMS) return false;
    for (const auto& a : attrs) {
        if (a.data().size() > RPCN_PROTO_BIN_MAX) return false;
        out[count++] = {view(a.data()), static_cast<uint16_t>(a.id().value()), 0};
    }
    return true;
}

bool fill_room(const np2_structs::RoomDataExternal& r, RpcnProtoRoom& out)
{
    if (!r.roomid() || r.roomgroup_size() > RPCN_PROTO_ITEMS ||
        r.roomsearchableintattrexternal_size() > RPCN_PROTO_ITEMS) return false;
    out.room = r.roomid();
    out.world = r.worldid();
    out.lobby = r.lobbyid();
    out.flags = r.flagattr();
    out.password_mask = r.passwordslotmask();
    out.server = static_cast<uint16_t>(r.serverid().value());
    out.public_slots = static_cast<uint16_t>(r.publicslotnum().value());
    out.private_slots = static_cast<uint16_t>(r.privateslotnum().value());
    out.open_public = static_cast<uint16_t>(r.openpublicslotnum().value());
    out.open_private = static_cast<uint16_t>(r.openprivateslotnum().value());
    out.max_slots = static_cast<uint16_t>(r.maxslot().value());
    out.members = static_cast<uint16_t>(r.curmembernum().value());
    if (r.has_owner() && r.owner().ByteSizeLong()) {
        if (r.owner().npid().empty() || r.owner().npid().size() > 16) return false;
        out.npid = view(r.owner().npid());
        out.name = view(r.owner().onlinename());
        out.avatar = view(r.owner().avatarurl());
    }
    for (const auto& g : r.roomgroup()) {
        if (g.label().size() > 8) return false;
        out.groups[out.group_count++] = {view(g.label()), g.slotnum(), g.curgroupmembernum(),
            static_cast<uint8_t>(g.groupid().value()), static_cast<uint8_t>(g.withpassword())};
    }
    for (const auto& a : r.roomsearchableintattrexternal())
        out.ints[out.int_count++] = {a.num(), static_cast<uint16_t>(a.id().value()), 0};
    return fill_bins(r.roomsearchablebinattrexternal(), out.searchable, out.searchable_count) &&
           fill_bins(r.roombinattrexternal(), out.bins, out.bin_count);
}
template<class Response>
int32_t deliver_rooms(const Response& msg, uint32_t start, uint32_t total,
                      RpcnProtoRoomSink sink, void* context)
{
    if (msg.rooms_size() > RPCN_PROTO_ITEMS) return 0;
    std::vector<RpcnProtoRoom> rooms(msg.rooms_size());
    for (int i = 0; i < msg.rooms_size(); ++i)
        if (!fill_room(msg.rooms(i), rooms[i])) return 0;
    return sink(context, start, total, rooms.data(), msg.rooms_size());
}
} // namespace

int32_t __cdecl decode_search(const uint8_t* data, uint32_t size,
                              RpcnProtoRoomSink sink, void* context) noexcept
{
    if (!data || !sink || size > RPCN_MATCH_REPLY_MAX) return 0;
    try {
        const int n = static_cast<int>(size);
        if (!matching_wire::valid(data, n, matching_wire::Scope::Reply)) return 0;
        np2_structs::SearchRoomResponse msg;
        if (!msg.ParseFromArray(data, n)) return 0;
        return deliver_rooms(msg, msg.startindex(), msg.total(), sink, context);
    } catch (...) {
        return 0;
    }
}

int32_t __cdecl decode_external(const uint8_t* data, uint32_t size,
                                RpcnProtoRoomSink sink, void* context) noexcept
{
    if (!data || !sink || size > RPCN_MATCH_REPLY_MAX) return 0;
    try {
        const int n = static_cast<int>(size);
        np2_structs::GetRoomDataExternalListResponse msg;
        if (!matching_wire::valid(data, n, matching_wire::Scope::ExternalList) ||
            !msg.ParseFromArray(data, n)) return 0;
        return deliver_rooms(msg, 0, 0, sink, context);
    } catch (...) {
        return 0;
    }
}
