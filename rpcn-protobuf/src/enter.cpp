#include "matching_wire.h"
#include <cstring>
#include <vector>

namespace {
using matching_wire::view;

bool add_bins(const RpcnProtoBins& src, google::protobuf::RepeatedPtrField<np2_structs::BinAttr>* dst)
{
    if (src.count > RPCN_PROTO_ITEMS) return false;
    for (uint32_t i = 0; i < src.count; ++i) {
        const auto& attr = src.items[i];
        if (attr.bytes.size > RPCN_PROTO_BIN_MAX || (attr.bytes.size && !attr.bytes.data)) return false;
        auto* a = dst->Add();
        a->mutable_id()->set_value(attr.id);
        if (attr.bytes.size) a->set_data(attr.bytes.data, attr.bytes.size);
    }
    return true;
}

bool optional_eight(RpcnProtoBytes bytes)
{
    return !bytes.size || (bytes.size == 8 && bytes.data);
}

template<class T>
bool common_fields(const RpcnProtoEnter& in, T& msg)
{
    if (!optional_eight(in.password) || !optional_eight(in.label)) return false;
    if (in.password.size) msg.set_roompassword(in.password.data, 8);
    if (in.label.size) msg.set_joinroomgrouplabel(in.label.data, 8);
    msg.mutable_teamid()->set_value(in.team);
    return add_bins(in.member, msg.mutable_roommemberbinattrinternal());
}

bool add_users(const RpcnProtoBytes* users, uint32_t count,
               google::protobuf::RepeatedPtrField<std::string>* dst)
{
    if (count > RPCN_PROTO_ITEMS) return false;
    for (uint32_t i = 0; i < count; ++i) {
        if (!users[i].data || !users[i].size || users[i].size > 16) return false;
        dst->Add()->assign(reinterpret_cast<const char*>(users[i].data), users[i].size);
    }
    return true;
}

bool create_fields(const RpcnProtoEnter& in, np2_structs::CreateJoinRoomRequest& msg)
{
    if (in.int_count > RPCN_PROTO_ITEMS || in.group_count > RPCN_PROTO_ITEMS ||
        !common_fields(in, msg) ||
        !add_bins(in.internal, msg.mutable_roombinattrinternal()) ||
        !add_bins(in.searchable, msg.mutable_roomsearchablebinattrexternal()) ||
        !add_bins(in.external, msg.mutable_roombinattrexternal()) ||
        !add_users(in.allowed, in.allowed_count, msg.mutable_alloweduser()) ||
        !add_users(in.blocked, in.blocked_count, msg.mutable_blockeduser())) return false;
    msg.set_worldid(in.world);
    msg.set_lobbyid(in.lobby);
    msg.set_maxslot(in.max_slots);
    msg.set_flagattr(in.flags);
    msg.set_passwordslotmask(in.password_mask);
    for (uint32_t i = 0; i < in.int_count; ++i) {
        auto* attr = msg.add_roomsearchableintattrexternal();
        attr->mutable_id()->set_value(in.ints[i].id);
        attr->set_num(in.ints[i].value);
    }
    for (uint32_t i = 0; i < in.group_count; ++i) {
        const auto& g = in.groups[i];
        if (!optional_eight(g.label)) return false;
        auto* group = msg.add_groupconfig();
        group->set_slotnum(g.slots);
        if (g.label.size) group->set_label(g.label.data, 8);
        group->set_withpassword(g.password != 0);
    }
    if (in.has_signal) {
        auto* opt = msg.mutable_sigoptparam();
        opt->mutable_type()->set_value(in.topology);
        opt->mutable_flag()->set_value(in.signal_flags);
        opt->mutable_hubmemberid()->set_value(in.hub);
    }
    return true;
}

int32_t serialize(const google::protobuf::MessageLite& msg, uint8_t* out, uint32_t capacity)
{
    const auto n = msg.ByteSizeLong();
    if (n > capacity || n > RPCN_MATCH_REQUEST_MAX) return -1;
    return msg.SerializeToArray(out, static_cast<int>(n)) ? static_cast<int32_t>(n) : -1;
}

bool group_view(const np2_structs::RoomGroup& g, RpcnProtoGroup& out)
{
    if (g.label().size() > 8) return false;
    out = {view(g.label()), g.slotnum(), g.curgroupmembernum(),
           static_cast<uint8_t>(g.groupid().value()), static_cast<uint8_t>(g.withpassword())};
    return true;
}

template<class T>
bool attr_view(const T& src, uint16_t author, RpcnProtoInternalAttr& out)
{
    if (src.data().data().size() > RPCN_PROTO_BIN_MAX) return false;
    out = {view(src.data().data()), src.updatedate(),
           static_cast<uint16_t>(src.data().id().value()), author};
    return true;
}

bool member_view(const np2_structs::RoomMemberDataInternal& src, RpcnProtoMember& dst)
{
    const auto& user = src.userinfo();
    if (user.npid().empty() || user.npid().size() > 16 || src.memberid() > UINT16_MAX ||
        src.roommemberbinattrinternal_size() > RPCN_PROTO_ITEMS) return false;
    dst.npid = view(user.npid());
    dst.name = view(user.onlinename());
    dst.avatar = view(user.avatarurl());
    dst.joined = src.joindate();
    dst.id = static_cast<uint16_t>(src.memberid());
    dst.team = static_cast<uint8_t>(src.teamid().value());
    dst.nat = static_cast<uint8_t>(src.nattype().value());
    dst.flags = src.flagattr();
    dst.has_group = src.has_roomgroup() && src.roomgroup().ByteSizeLong();
    if (dst.has_group && !group_view(src.roomgroup(), dst.group)) return false;
    for (const auto& attr : src.roommemberbinattrinternal())
        if (!attr_view(attr, 0, dst.attrs[dst.attr_count++])) return false;
    return true;
}

int32_t deliver(const np2_structs::RoomDataInternal& src,
                const np2_structs::JoinRoomResponse* join, RpcnProtoEnterSink sink, void* context)
{
    if (!src.roomid() || src.memberlist_size() > RPCN_PROTO_ITEMS ||
        src.roomgroup_size() > RPCN_PROTO_ITEMS || src.roombinattrinternal_size() > RPCN_PROTO_ITEMS)
        return 0;
    RpcnProtoInternalRoom room{};
    room.room = src.roomid();
    room.lobby = src.lobbyid();
    room.world = src.worldid();
    room.server = static_cast<uint16_t>(src.serverid().value());
    room.password_mask = src.passwordslotmask();
    room.max_slots = src.maxslot();
    room.owner = static_cast<uint16_t>(src.ownerid().value());
    room.flags = src.flagattr();
    std::vector<RpcnProtoMember> members(src.memberlist_size());
    for (const auto& m : src.memberlist())
        if (!member_view(m, members[room.member_count++])) return 0;
    room.members = members.data();
    for (const auto& g : src.roomgroup())
        if (!group_view(g, room.groups[room.group_count++])) return 0;
    for (const auto& a : src.roombinattrinternal())
        if (!attr_view(a, static_cast<uint16_t>(a.updatememberid().value()),
                       room.attrs[room.attr_count++])) return 0;
    // Field 2 of CreateRoomResponse is an OptParam, never a peer address.
    if (join) {
        if (join->signaling_data_size() > RPCN_PROTO_ITEMS) return 0;
        for (const auto& s : join->signaling_data()) {
            const auto& addr = s.addr();
            if (addr.ip().size() != 4 || !addr.port().value()) continue;
            auto& peer = room.peers[room.peer_count++];
            peer.id = static_cast<uint16_t>(s.member_id().value());
            std::memcpy(peer.endpoint.ip, addr.ip().data(), 4);
            peer.endpoint.port = static_cast<uint16_t>(addr.port().value());
        }
    }
    return sink(context, &room);
}
} // namespace

int32_t __cdecl encode_enter(uint32_t command, const RpcnProtoEnter* in,
                            uint8_t* out, uint32_t capacity) noexcept
{
    if (!in || !out) return -1;
    try {
        if (command == RPCN_PROTO_CREATE) {
            np2_structs::CreateJoinRoomRequest msg;
            return create_fields(*in, msg) ? serialize(msg, out, capacity) : -1;
        }
        if (command != RPCN_PROTO_JOIN || in->presence.size > 16) return -1;
        np2_structs::JoinRoomRequest msg;
        if (!common_fields(*in, msg)) return -1;
        msg.set_roomid(in->room);
        if (in->presence.size) {
            if (!in->presence.data) return -1;
            msg.mutable_optdata()->set_data(in->presence.data, in->presence.size);
            msg.mutable_optdata()->set_len(in->presence.size);
        }
        return serialize(msg, out, capacity);
    } catch (...) {
        return -1;
    }
}

int32_t __cdecl decode_enter(uint32_t command, const uint8_t* data, uint32_t size,
                            RpcnProtoEnterSink sink, void* context) noexcept
{
    if (!data || !size || !sink || size > RPCN_MATCH_REPLY_MAX) return 0;
    try {
        const int n = static_cast<int>(size);
        if (command == RPCN_PROTO_CREATE) {
            np2_structs::CreateRoomResponse msg;
            if (!matching_wire::valid(data, n, matching_wire::Scope::Create) ||
                !msg.ParseFromArray(data, n)) return 0;
            return deliver(msg.internal(), nullptr, sink, context);
        }
        if (command != RPCN_PROTO_JOIN) return 0;
        np2_structs::JoinRoomResponse msg;
        if (!matching_wire::valid(data, n, matching_wire::Scope::Join) ||
            !msg.ParseFromArray(data, n)) return 0;
        return deliver(msg.room_data(), &msg, sink, context);
    } catch (...) {
        return 0;
    }
}

int32_t __cdecl encode_room(uint32_t command, const RpcnProtoRoomRequest* in,
                           uint8_t* out, uint32_t capacity) noexcept
{
    if (!in || !out || in->id_count > RPCN_PROTO_ITEMS || in->room_count > RPCN_PROTO_ITEMS ||
        in->int_count > RPCN_PROTO_ITEMS || in->group_count > RPCN_PROTO_ITEMS) return -1;
    try {
        switch (command) {
        case RPCN_PROTO_GET_MEMBER: {
            np2_structs::GetRoomMemberDataInternalRequest msg;
            msg.set_roomid(in->room);
            msg.mutable_memberid()->set_value(in->member_id);
            for (uint32_t i = 0; i < in->id_count; ++i) msg.add_attrid()->set_value(in->ids[i]);
            return serialize(msg, out, capacity);
        }
        case RPCN_PROTO_SET_MEMBER: {
            np2_structs::SetRoomMemberDataInternalRequest msg;
            msg.set_roomid(in->room);
            msg.mutable_memberid()->set_value(in->member_id);
            msg.mutable_teamid()->set_value(in->team);
            if (!add_bins(in->bins, msg.mutable_roommemberbinattrinternal())) return -1;
            return serialize(msg, out, capacity);
        }
        case RPCN_PROTO_SET_USER: {
            np2_structs::SetUserInfo msg;
            msg.mutable_serverid()->set_value(in->server);
            if (!add_bins(in->bins, msg.mutable_userbinattr())) return -1;
            return serialize(msg, out, capacity);
        }
        case RPCN_PROTO_LEAVE: {
            np2_structs::LeaveRoomRequest msg;
            msg.set_roomid(in->room);
            if (in->presence.size) {
                if (in->presence.size > 16 || !in->presence.data) return -1;
                msg.mutable_optdata()->set_data(in->presence.data, in->presence.size);
                msg.mutable_optdata()->set_len(in->presence.size);
            }
            return serialize(msg, out, capacity);
        }
        case RPCN_PROTO_EXTERNAL_LIST: {
            np2_structs::GetRoomDataExternalListRequest msg;
            for (uint32_t i = 0; i < in->room_count; ++i) msg.add_roomids(in->rooms[i]);
            for (uint32_t i = 0; i < in->id_count; ++i) msg.add_attrids()->set_value(in->ids[i]);
            return serialize(msg, out, capacity);
        }
        case RPCN_PROTO_SET_EXTERNAL: {
            np2_structs::SetRoomDataExternalRequest msg;
            msg.set_roomid(in->room);
            for (uint32_t i = 0; i < in->int_count; ++i) {
                auto* a = msg.add_roomsearchableintattrexternal();
                a->mutable_id()->set_value(in->ints[i].id);
                a->set_num(in->ints[i].value);
            }
            if (!add_bins(in->searchable, msg.mutable_roomsearchablebinattrexternal()) ||
                !add_bins(in->bins, msg.mutable_roombinattrexternal())) return -1;
            return serialize(msg, out, capacity);
        }
        case RPCN_PROTO_GET_INTERNAL: {
            np2_structs::GetRoomDataInternalRequest msg;
            msg.set_roomid(in->room);
            for (uint32_t i = 0; i < in->id_count; ++i) msg.add_attrid()->set_value(in->ids[i]);
            return serialize(msg, out, capacity);
        }
        case RPCN_PROTO_SET_INTERNAL: {
            np2_structs::SetRoomDataInternalRequest msg;
            msg.set_roomid(in->room);
            msg.set_flagfilter(in->flag_filter);
            msg.set_flagattr(in->flags);
            if (!add_bins(in->bins, msg.mutable_roombinattrinternal())) return -1;
            for (uint32_t i = 0; i < in->group_count; ++i) {
                auto* g = msg.add_passwordconfig();
                g->mutable_groupid()->set_value(in->groups[i].id);
                g->set_withpassword(in->groups[i].password != 0);
            }
            // An explicit zero clears the mask. Absence leaves it unchanged.
            if (in->has_mask) msg.add_passwordslotmask(in->password_mask);
            for (uint32_t i = 0; i < in->id_count; ++i)
                msg.add_ownerprivilegerank()->set_value(in->ids[i]);
            return serialize(msg, out, capacity);
        }
        default: return -1;
        }
    } catch (...) {
        return -1;
    }
}

int32_t __cdecl decode_internal(const uint8_t* data, uint32_t size,
                               RpcnProtoEnterSink sink, void* context) noexcept
{
    if (!data || !size || !sink || size > RPCN_MATCH_REPLY_MAX) return 0;
    try {
        const int n = static_cast<int>(size);
        np2_structs::RoomDataInternal msg;
        if (!matching_wire::valid(data, n, matching_wire::Scope::Internal) ||
            !msg.ParseFromArray(data, n)) return 0;
        return deliver(msg, nullptr, sink, context);
    } catch (...) {
        return 0;
    }
}

int32_t __cdecl decode_members(uint32_t command, const uint8_t* data, uint32_t size,
                              RpcnProtoMemberSink sink, void* context) noexcept
{
    using namespace matching_wire;
    if (!data || !sink || size > RPCN_MATCH_REPLY_MAX) return 0;
    try {
        const int n = static_cast<int>(size);
        if (command == RPCN_PROTO_GET_MEMBER) {
            np2_structs::RoomMemberDataInternal msg;
            RpcnProtoMember member{};
            if (!valid(data, n, Scope::Member) || !msg.ParseFromArray(data, n) ||
                !member_view(msg, member)) return 0;
            return sink(context, &member, 1);
        }
        if (command != RPCN_PROTO_EXTERNAL_MEMBERS) return 0;
        np2_structs::GetRoomMemberDataExternalListResponse msg;
        if (!valid(data, n, Scope::MemberList) || !msg.ParseFromArray(data, n) ||
            msg.members_size() > RPCN_PROTO_ITEMS) return 0;
        std::vector<RpcnProtoMember> members(msg.members_size());
        for (int i = 0; i < msg.members_size(); ++i) {
            const auto& src = msg.members(i);
            const auto& user = src.userinfo();
            if (user.npid().empty() || user.npid().size() > 16) return 0;
            auto& dst = members[i];
            dst.npid = view(user.npid());
            dst.name = view(user.onlinename());
            dst.avatar = view(user.avatarurl());
            dst.joined = src.joindate();
            dst.role = static_cast<uint8_t>(src.role().value());
        }
        return sink(context, members.data(), msg.members_size());
    } catch (...) {
        return 0;
    }
}

namespace {
struct SnapshotSink {
    RpcnProtoNoticeSink sink;
    void* context;
};

int32_t __cdecl room_changed(void* opaque, const RpcnProtoInternalRoom* room)
{
    const auto& callback = *static_cast<SnapshotSink*>(opaque);
    RpcnProtoNotice notice{};
    notice.snapshot = room;
    return callback.sink(callback.context, &notice);
}

template<class T>
bool notice_fields(const T& msg, RpcnProtoNotice& notice)
{
    const auto& opt = msg.optdata();
    if (opt.len() > 16 || opt.len() > opt.data().size()) return false;
    notice.cause = static_cast<uint8_t>(msg.eventcause().value());
    notice.presence = view(opt.data());
    notice.presence.size = opt.len();
    return true;
}

int32_t member_transition(const np2_structs::RoomMemberUpdateInfo& msg,
                          const np2_structs::SignalingAddr* addr,
                          RpcnProtoNoticeSink sink, void* context)
{
    RpcnProtoMember member{};
    RpcnProtoNotice notice{};
    if (!notice_fields(msg, notice) || !member_view(msg.roommemberdatainternal(), member)) return 0;
    notice.member = &member;
    if (addr && addr->ip().size() == 4 && addr->port().value()) {
        std::memcpy(notice.endpoint.ip, addr->ip().data(), 4);
        notice.endpoint.port = static_cast<uint16_t>(addr->port().value());
    }
    return sink(context, &notice);
}
} // namespace

int32_t __cdecl decode_notice(uint32_t type, uint64_t room, const uint8_t* data, uint32_t size,
                             RpcnProtoNoticeSink sink, void* context) noexcept
{
    using namespace matching_wire;
    if (!room || !data || !sink || size > RPCN_NOTIFICATION_MAX - (type ? 12 : 4)) return 0;
    const int n = static_cast<int>(size);
    try {
        switch (type) {
        case 0: {
            np2_structs::NotificationUserJoinedRoom msg;
            if (!valid(data, n, Scope::Joined) || !msg.ParseFromArray(data, n) ||
                msg.room_id() != room) return 0;
            return member_transition(msg.update_info(), &msg.signaling(), sink, context);
        }
        case 1: {
            np2_structs::RoomMemberUpdateInfo msg;
            if (!valid(data, n, Scope::Left) || !msg.ParseFromArray(data, n)) return 0;
            return member_transition(msg, nullptr, sink, context);
        }
        case 2: {
            np2_structs::RoomUpdateInfo msg;
            RpcnProtoNotice notice{};
            if (!valid(data, n, Scope::Destroyed) || !msg.ParseFromArray(data, n) ||
                !notice_fields(msg, notice)) return 0;
            notice.error = msg.errorcode();
            return sink(context, &notice);
        }
        case 3: {
            np2_structs::RoomDataInternalUpdateInfo msg;
            if (!valid(data, n, Scope::RoomChange) || !msg.ParseFromArray(data, n) ||
                msg.newroomdatainternal().roomid() != room) return 0;
            SnapshotSink callback{sink, context};
            return deliver(msg.newroomdatainternal(), nullptr, room_changed, &callback);
        }
        case 4: {
            np2_structs::RoomMemberDataInternalUpdateInfo msg;
            RpcnProtoMember member{};
            RpcnProtoNotice notice{};
            if (!valid(data, n, Scope::MemberChange) || !msg.ParseFromArray(data, n) ||
                !member_view(msg.newroommemberdatainternal(), member)) return 0;
            notice.member = &member;
            return sink(context, &notice);
        }
        default: return 0;
        }
    } catch (...) {
        return 0;
    }
}
