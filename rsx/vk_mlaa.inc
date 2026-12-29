/* NPUB31347 scene AA. The two blits identify the source at the guest
   interrupt. Keep the guest path whenever CPU writeback is requested. */
static struct {
    VkPipeline pipe;
    VkPipelineLayout layout;
    VkDescriptorSetLayout bindings;
    VkDescriptorPool pool;
    VkDescriptorSet set;
    VkBuffer buffer;
    VkDeviceMemory memory;
    uint32_t width, height;
    int attempted;
} aa;

static int mlaa_prepare(uint32_t w,uint32_t h){
    if(aa.attempted) return aa.pipe && aa.width==w && aa.height==h;
    aa.attempted=1;
    VkQueueFamilyProperties families[32];
    uint32_t count=ARRAYSIZE(families), family=rsxvk_qfam();
    vkGetPhysicalDeviceQueueFamilyProperties(g_phys,&count,families);
    if(family>=count || !(families[family].queueFlags&VK_QUEUE_COMPUTE_BIT)) return 0;
    VkPhysicalDeviceProperties props;
    vkGetPhysicalDeviceProperties(g_phys,&props);
    VkDeviceSize bytes=(VkDeviceSize)w*h*8;
    if(bytes>props.limits.maxStorageBufferRange ||
       props.limits.maxComputeWorkGroupInvocations<256) return 0;

    VkShaderModule shader=VK_NULL_HANDLE;
    VkBufferCreateInfo bi={.sType=VK_STRUCTURE_TYPE_BUFFER_CREATE_INFO,.size=bytes,
        .usage=VK_BUFFER_USAGE_STORAGE_BUFFER_BIT|VK_BUFFER_USAGE_TRANSFER_SRC_BIT|
               VK_BUFFER_USAGE_TRANSFER_DST_BIT};
    if(vkCreateBuffer(g_dev,&bi,NULL,&aa.buffer)) goto fail;
    VkMemoryRequirements mr;
    vkGetBufferMemoryRequirements(g_dev,aa.buffer,&mr);
    uint32_t type=mem_type(mr.memoryTypeBits,VK_MEMORY_PROPERTY_DEVICE_LOCAL_BIT);
    VkMemoryAllocateInfo mi={.sType=VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_INFO,
        .allocationSize=mr.size,.memoryTypeIndex=type};
    if(type==UINT32_MAX || vkAllocateMemory(g_dev,&mi,NULL,&aa.memory) ||
       vkBindBufferMemory(g_dev,aa.buffer,aa.memory,0)) goto fail;
    VkDescriptorSetLayoutBinding binding={.descriptorType=VK_DESCRIPTOR_TYPE_STORAGE_BUFFER,
        .descriptorCount=1,.stageFlags=VK_SHADER_STAGE_COMPUTE_BIT};
    VkDescriptorSetLayoutCreateInfo di={.sType=VK_STRUCTURE_TYPE_DESCRIPTOR_SET_LAYOUT_CREATE_INFO,
        .bindingCount=1,.pBindings=&binding};
    if(vkCreateDescriptorSetLayout(g_dev,&di,NULL,&aa.bindings)) goto fail;
    VkDescriptorPoolSize ps={VK_DESCRIPTOR_TYPE_STORAGE_BUFFER,1};
    VkDescriptorPoolCreateInfo pi={.sType=VK_STRUCTURE_TYPE_DESCRIPTOR_POOL_CREATE_INFO,
        .maxSets=1,.poolSizeCount=1,.pPoolSizes=&ps};
    if(vkCreateDescriptorPool(g_dev,&pi,NULL,&aa.pool)) goto fail;
    VkDescriptorSetAllocateInfo ai={.sType=VK_STRUCTURE_TYPE_DESCRIPTOR_SET_ALLOCATE_INFO,
        .descriptorPool=aa.pool,.descriptorSetCount=1,.pSetLayouts=&aa.bindings};
    if(vkAllocateDescriptorSets(g_dev,&ai,&aa.set)) goto fail;
    VkDescriptorBufferInfo info={aa.buffer,0,bytes};
    VkWriteDescriptorSet write={.sType=VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET,
        .dstSet=aa.set,.descriptorCount=1,.descriptorType=VK_DESCRIPTOR_TYPE_STORAGE_BUFFER,
        .pBufferInfo=&info};
    vkUpdateDescriptorSets(g_dev,1,&write,0,NULL);

    VkPushConstantRange range={VK_SHADER_STAGE_COMPUTE_BIT,0,8};
    VkPipelineLayoutCreateInfo li={.sType=VK_STRUCTURE_TYPE_PIPELINE_LAYOUT_CREATE_INFO,
        .setLayoutCount=1,.pSetLayouts=&aa.bindings,.pushConstantRangeCount=1,.pPushConstantRanges=&range};
    if(vkCreatePipelineLayout(g_dev,&li,NULL,&aa.layout)) goto fail;
    static const uint32_t code[]={
#include "mlaa_spv.inc"
    };
    VkShaderModuleCreateInfo si={.sType=VK_STRUCTURE_TYPE_SHADER_MODULE_CREATE_INFO,
        .codeSize=sizeof code,.pCode=code};
    if(vkCreateShaderModule(g_dev,&si,NULL,&shader)) goto fail;
    VkComputePipelineCreateInfo ci={.sType=VK_STRUCTURE_TYPE_COMPUTE_PIPELINE_CREATE_INFO,
        .layout=aa.layout,.stage={.sType=VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO,
        .stage=VK_SHADER_STAGE_COMPUTE_BIT,.module=shader,.pName="main"}};
    if(vkCreateComputePipelines(g_dev,VK_NULL_HANDLE,1,&ci,NULL,&aa.pipe)) goto fail;
    vkDestroyShaderModule(g_dev,shader,NULL);
    aa.width=w; aa.height=h;
    return 1;
fail:
    vkDestroyShaderModule(g_dev,shader,NULL);
    vkDestroyPipelineLayout(g_dev,aa.layout,NULL);
    vkDestroyDescriptorPool(g_dev,aa.pool,NULL);
    vkDestroyDescriptorSetLayout(g_dev,aa.bindings,NULL);
    vkDestroyBuffer(g_dev,aa.buffer,NULL);
    vkFreeMemory(g_dev,aa.memory,NULL);
    aa.pipe=VK_NULL_HANDLE;
    return 0;
}

static void mlaa_barrier(VkPipelineStageFlags from,VkAccessFlags src,
                         VkPipelineStageFlags to,VkAccessFlags dst){
    VkMemoryBarrier b={.sType=VK_STRUCTURE_TYPE_MEMORY_BARRIER,
        .srcAccessMask=src,.dstAccessMask=dst};
    vkCmdPipelineBarrier(g_cmd,from,to,0,1,&b,0,NULL,0,NULL);
}

int rsxd_compute_mlaa(uint32_t ea){
    static int enabled=-1;
    if(enabled<0){
        const char* v=config_tuning("Optimizations","VULKAN_MLAA");
        enabled=v && !strcmp(v,"1") && !config_advanced("PS3_RSX_WB");
    }
    if(!enabled || g_up<=0 || g_vr || g_nwb<2 || !ea) return 0;
    const Writeback *a=&g_wb[g_nwb-2], *b=a+1;
    if(a->dea!=ea || b->dea!=ea+4096 || a->pitch!=4608 || b->pitch!=4608 ||
       a->ow!=1024 || b->ow!=128 || a->oh!=648 || b->oh!=648 ||
       a->source!=g_local_ea+0x2c70000 || b->source!=a->source+4096) return 0;
    Surf* s=surf_exact(a->source,1152,648);
    if(!s || s->isf || s->layers!=1 || s->layout!=2 ||
       s->cver!=a->version || s->cver!=b->version) return 0;
    uint32_t w=s->gpu_w,h=s->gpu_h;
    if(!mlaa_prepare(w,h)) return 0;

    rp_end(); cmd_begin();
    // Reuse a single scratch allocation in FIFO order across frames.
    mlaa_barrier(VK_PIPELINE_STAGE_TRANSFER_BIT|VK_PIPELINE_STAGE_COMPUTE_SHADER_BIT,
                 VK_ACCESS_TRANSFER_READ_BIT|VK_ACCESS_SHADER_READ_BIT,
                 VK_PIPELINE_STAGE_TRANSFER_BIT,VK_ACCESS_TRANSFER_WRITE_BIT);
    VkBufferImageCopy copy={.imageSubresource={VK_IMAGE_ASPECT_COLOR_BIT,0,0,1},
        .imageExtent={w,h,1}};
    vkCmdCopyImageToBuffer(g_cmd,s->img,VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL,aa.buffer,1,&copy);
    mlaa_barrier(VK_PIPELINE_STAGE_TRANSFER_BIT,VK_ACCESS_TRANSFER_WRITE_BIT,
                 VK_PIPELINE_STAGE_COMPUTE_SHADER_BIT,VK_ACCESS_SHADER_READ_BIT|VK_ACCESS_SHADER_WRITE_BIT);
    vkCmdBindPipeline(g_cmd,VK_PIPELINE_BIND_POINT_COMPUTE,aa.pipe);
    vkCmdBindDescriptorSets(g_cmd,VK_PIPELINE_BIND_POINT_COMPUTE,aa.layout,0,1,&aa.set,0,NULL);
    uint32_t size[2]={w,h};
    vkCmdPushConstants(g_cmd,aa.layout,VK_SHADER_STAGE_COMPUTE_BIT,0,sizeof size,size);
    vkCmdDispatch(g_cmd,(w+15)/16,(h+15)/16,1);
    mlaa_barrier(VK_PIPELINE_STAGE_COMPUTE_SHADER_BIT,VK_ACCESS_SHADER_WRITE_BIT,
                 VK_PIPELINE_STAGE_TRANSFER_BIT,VK_ACCESS_TRANSFER_READ_BIT);
    surf_to_dst(s);
    copy.bufferOffset=(VkDeviceSize)w*h*4;
    vkCmdCopyBufferToImage(g_cmd,aa.buffer,s->img,VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL,1,&copy);
    surf_dst_done(s);
    return 1;
}
