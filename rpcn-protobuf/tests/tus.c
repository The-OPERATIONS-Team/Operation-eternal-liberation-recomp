#include "game_tus.c"
#include "abi.h"
#include "fixtures.h"
#include <assert.h>

void compare_tus(void)
{
    const RpcnProtoApi* api = rpcn_proto_load();
    uint8_t packet[512], guest[1024] = {0};
    RpcnProtoTusRequest r = {.user=tus_id("User1"), .count=3,
        .slots={0,5,10}, .values={-12,0,42}};
    assert(api->encode_tus(SET_VARIABLES,&r,packet,sizeof(packet)) == sizeof(tus_vars));
    assert(!memcmp(packet,tus_vars,sizeof(tus_vars)));
    r.count = 65;
    assert(api->encode_tus(SET_VARIABLES,&r,packet,sizeof(packet)) < 0);
    const uint8_t data[] = {0,1,2,3}, info[] = {7,0};
    r = (RpcnProtoTusRequest){.user=tus_id("User1"), .author=tus_id("User1"),
        .count=1, .slots={1}, .has_date=1, .data={data,4}, .info={info,2}};
    assert(api->encode_tus(SET_DATA,&r,packet,sizeof(packet)) == sizeof(tus_set));
    assert(!memcmp(packet,tus_set,sizeof(tus_set)));
    assert(api->encode_tus(SET_DATA,&r,packet,sizeof(tus_set)-1) < 0);
    r.info.size = INFO_MAX + 1;
    assert(api->encode_tus(SET_DATA,&r,packet,sizeof(packet)) < 0);
    r.info.size = 0;
    r.data.size = DATA_MAX + 1;
    assert(api->encode_tus(SET_DATA,&r,packet,sizeof(packet)) < 0);

    Transaction tx = {.command=GET_DATA, .out=8, .capacity=1, .data_out=512};
    Status original = {0};
    Bytes payload = {0};
    assert(decode_data((Bytes){tus_get,sizeof(tus_get)},&original,&payload));
    memset(packet,0,5);
    packet[1] = sizeof(tus_get);
    memcpy(packet+5,tus_get,sizeof(tus_get));
    packet[1]--;
    assert(handle_reply(&tx,packet,sizeof(tus_get)+4,guest) == BAD_REPLY);
    packet[1]++;
    packet[9] = '!';
    assert(handle_reply(&tx,packet,sizeof(tus_get)+5,guest) == BAD_REPLY);
    memcpy(packet+5,tus_get,sizeof(tus_get));
    assert(handle_reply(&tx,packet,sizeof(tus_get)+5,guest) == 1);
    memset(packet,0xff,sizeof(packet));
    assert(tx.read_storage && tx.read_remaining.size == 3);
    tx.capacity = 8;
    tx.data_out++;
    assert(copy_read_data(&tx,guest) == 3);
    assert(PPU_LD(guest,48) == original.timestamp && payload.size == 4);
    assert(!memcmp(guest+512,payload.data,4) && !memcmp(guest+112,info,2));
    assert(!strcmp((char*)guest+8,"User1") && !strcmp((char*)guest+56,"User1"));
    release_reply(&tx);
    assert(!tx.read_storage && !tx.read_remaining.data);
}
