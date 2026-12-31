#pragma once
#include "rpcn_proto.h"
#include "np2_structs.pb.h"
#include <google/protobuf/io/coded_stream.h>
#include <google/protobuf/wire_format_lite.h>

namespace matching_wire {
using google::protobuf::io::CodedInputStream;
using google::protobuf::internal::WireFormatLite;

// Generated uint32 fields lose high bits before their accessors run. Check
// the original wire width of the PS3 uint8/uint16 wrappers only. Skip all
// other fields (including opaque binary attributes) via Protobuf Lite.
enum class Scope { Reply, ExternalList, Room, Group, Attribute, U8, U16,
                   Create, Join, Internal, Member, RoomAttr, MemberAttr, Peer, Endpoint,
                   MemberList, ExternalMember, Joined, Left, Destroyed, RoomChange, MemberChange, Presence };
inline bool check_widths(CodedInputStream& in, Scope scope)
{
    using Room = np2_structs::RoomDataExternal;
    while (in.BytesUntilLimit() > 0) {
        const auto tag = in.ReadTag();
        if (!tag) return false;
        if (((scope == Scope::U8 || scope == Scope::U16) && tag == 8) ||
            (scope == Scope::Member && tag == (3 << 3)) ||
            (scope == Scope::Presence && tag == (2 << 3))) {
            const auto start = in.CurrentPosition();
            uint64_t value;
            if (!in.ReadVarint64(&value) || in.CurrentPosition() - start > 3 ||
                value > (scope == Scope::U8 ? UINT8_MAX : UINT16_MAX)) return false;
            continue;
        }
        const auto field = tag >> 3;
        auto nested = scope;
        if ((scope == Scope::Reply && field == np2_structs::SearchRoomResponse::kRoomsFieldNumber) ||
            (scope == Scope::ExternalList && field == np2_structs::GetRoomDataExternalListResponse::kRoomsFieldNumber))
            nested = Scope::Room;
        else if (scope == Scope::Room) {
            switch (field) {
            case Room::kServerIdFieldNumber:
            case Room::kPublicSlotNumFieldNumber:
            case Room::kPrivateSlotNumFieldNumber:
            case Room::kOpenPublicSlotNumFieldNumber:
            case Room::kMaxSlotFieldNumber:
            case Room::kOpenPrivateSlotNumFieldNumber:
            case Room::kCurMemberNumFieldNumber: nested = Scope::U16; break;
            case Room::kRoomGroupFieldNumber: nested = Scope::Group; break;
            case Room::kRoomSearchableIntAttrExternalFieldNumber:
            case Room::kRoomSearchableBinAttrExternalFieldNumber:
            case Room::kRoomBinAttrExternalFieldNumber: nested = Scope::Attribute; break;
            }
        } else if (field == 1 && scope == Scope::Group) nested = Scope::U8;
        else if (field == 1 && scope == Scope::Attribute) nested = Scope::U16;
        else if ((scope == Scope::Create || scope == Scope::Join) && field == 1)
            nested = Scope::Internal;
        else if (scope == Scope::Join && field == 2) nested = Scope::Peer;
        else if (scope == Scope::Peer && field == 1) nested = Scope::U16;
        else if (scope == Scope::Peer && field == 2) nested = Scope::Endpoint;
        else if (scope == Scope::Endpoint && field == 2) nested = Scope::U16;
        else if (scope == Scope::Internal) {
            switch (field) {
            case 1: case 8: nested = Scope::U16; break;
            case 7: nested = Scope::Member; break;
            case 9: nested = Scope::Group; break;
            case 11: nested = Scope::RoomAttr; break;
            }
        } else if (scope == Scope::Member) {
            switch (field) {
            case 4: case 6: nested = Scope::U8; break;
            case 5: nested = Scope::Group; break;
            case 8: nested = Scope::MemberAttr; break;
            }
        } else if (scope == Scope::RoomAttr && field == 2) nested = Scope::U16;
        else if ((scope == Scope::RoomAttr && field == 3) ||
                 (scope == Scope::MemberAttr && field == 2)) nested = Scope::Attribute;
        else if (scope == Scope::MemberList && field == 1) nested = Scope::ExternalMember;
        else if (scope == Scope::ExternalMember && field == 3) nested = Scope::U8;
        else if (scope == Scope::Joined && field == 2) nested = Scope::Left;
        else if (scope == Scope::Joined && field == 3) nested = Scope::Endpoint;
        else if (scope == Scope::Left && field == 1) nested = Scope::Member;
        else if (scope == Scope::Left && field == 2) nested = Scope::U8;
        else if (scope == Scope::Destroyed && field == 1) nested = Scope::U8;
        else if ((scope == Scope::Left || scope == Scope::Destroyed) && field == 3) nested = Scope::Presence;
        else if (scope == Scope::RoomChange && field == 1) nested = Scope::Internal;
        else if (scope == Scope::MemberChange && field == 1) nested = Scope::Member;
        if (scope == nested) {
            if (!WireFormatLite::SkipField(&in, tag)) return false;
        } else {
            int n;
            if ((tag & 7) != 2 || !in.ReadVarintSizeAsInt(&n) || n > in.BytesUntilLimit()) return false;
            const auto prev = in.PushLimit(n);
            if (!check_widths(in, nested)) return false;
            in.PopLimit(prev);
        }
    }
    return true;
}

inline RpcnProtoBytes view(const std::string& s)
{
    return {reinterpret_cast<const uint8_t*>(s.data()), static_cast<uint32_t>(s.size())};
}

inline bool valid(const uint8_t* data, int n, Scope scope)
{
    CodedInputStream input(data, n);
    const auto limit = input.PushLimit(n);
    const bool ok = check_widths(input, scope);
    input.PopLimit(limit);
    return ok;
}
} // namespace matching_wire
