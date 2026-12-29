#include <vulkan/vulkan.h>
#include "ChannelOverlap.h"
#include <cassert>
#include <random>
#include <cstdio>
#include <cstring>
#include <vector>
#define OK(x) assert((x)==VK_SUCCESS)
int main(){
 VkInstanceCreateInfo ic{VK_STRUCTURE_TYPE_INSTANCE_CREATE_INFO}; VkInstance inst; OK(vkCreateInstance(&ic,0,&inst));
 VkPhysicalDevice phy;unsigned one=1; OK(vkEnumeratePhysicalDevices(inst,&one,&phy)); float pr=1;
 VkDeviceQueueCreateInfo qc{VK_STRUCTURE_TYPE_DEVICE_QUEUE_CREATE_INFO};qc.queueCount=1;qc.pQueuePriorities=&pr;
 VkDeviceCreateInfo dc{VK_STRUCTURE_TYPE_DEVICE_CREATE_INFO};dc.queueCreateInfoCount=1;dc.pQueueCreateInfos=&qc;VkDevice d;OK(vkCreateDevice(phy,&dc,0,&d));VkQueue q;vkGetDeviceQueue(d,0,0,&q);
 VkDescriptorSetLayoutBinding bindings[2]{};VkDescriptorPoolSize sizes[2]{};VkDescriptorBufferInfo buffers[2]{};void *ptr[2];
 for(unsigned i=0;i<2;i++){
 auto type=i?VK_DESCRIPTOR_TYPE_STORAGE_BUFFER:VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER;
 bindings[i]={i,type,1,VK_SHADER_STAGE_COMPUTE_BIT,nullptr};sizes[i]={type,1};
 VkBufferCreateInfo bi{VK_STRUCTURE_TYPE_BUFFER_CREATE_INFO};bi.size=i?32:15376;bi.usage=i?VK_BUFFER_USAGE_STORAGE_BUFFER_BIT:VK_BUFFER_USAGE_UNIFORM_BUFFER_BIT;
 buffers[i].range=bi.size; OK(vkCreateBuffer(d,&bi,0,&buffers[i].buffer));
 VkMemoryRequirements req;vkGetBufferMemoryRequirements(d,buffers[i].buffer,&req);VkMemoryAllocateInfo ai{VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_INFO};ai.allocationSize=req.size;VkDeviceMemory mem;OK(vkAllocateMemory(d,&ai,0,&mem));OK(vkBindBufferMemory(d,buffers[i].buffer,mem,0));OK(vkMapMemory(d,mem,0,bi.size,0,&ptr[i]));
 }
 VkDescriptorSetLayoutCreateInfo sl{VK_STRUCTURE_TYPE_DESCRIPTOR_SET_LAYOUT_CREATE_INFO};sl.bindingCount=2;sl.pBindings=bindings;VkDescriptorSetLayout setlayout;OK(vkCreateDescriptorSetLayout(d,&sl,0,&setlayout));
 VkDescriptorPoolCreateInfo pc{VK_STRUCTURE_TYPE_DESCRIPTOR_POOL_CREATE_INFO};pc.maxSets=1;pc.poolSizeCount=2;pc.pPoolSizes=sizes;VkDescriptorPool pool;OK(vkCreateDescriptorPool(d,&pc,0,&pool));
 VkDescriptorSetAllocateInfo si{VK_STRUCTURE_TYPE_DESCRIPTOR_SET_ALLOCATE_INFO};si.descriptorPool=pool;si.descriptorSetCount=1;si.pSetLayouts=&setlayout;VkDescriptorSet ds;OK(vkAllocateDescriptorSets(d,&si,&ds));
 for(unsigned i=0;i<2;i++){VkWriteDescriptorSet wr{VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET};wr.dstSet=ds;wr.dstBinding=i;wr.descriptorCount=1;wr.descriptorType=sizes[i].type;wr.pBufferInfo=buffers+i;vkUpdateDescriptorSets(d,1,&wr,0,0);}
 VkPipelineLayoutCreateInfo li{VK_STRUCTURE_TYPE_PIPELINE_LAYOUT_CREATE_INFO};li.setLayoutCount=1;li.pSetLayouts=&setlayout;VkPipelineLayout layout;OK(vkCreatePipelineLayout(d,&li,0,&layout));
 FILE *f=fopen("comp.spv","rb");unsigned spv[65536];VkShaderModuleCreateInfo sm{VK_STRUCTURE_TYPE_SHADER_MODULE_CREATE_INFO};sm.codeSize=fread(spv,1,sizeof spv,f);sm.pCode=spv;VkShaderModule shader;OK(vkCreateShaderModule(d,&sm,0,&shader));
 VkComputePipelineCreateInfo ci{VK_STRUCTURE_TYPE_COMPUTE_PIPELINE_CREATE_INFO};ci.stage={VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO};ci.stage.stage=VK_SHADER_STAGE_COMPUTE_BIT;ci.stage.pName="main";ci.stage.module=shader;ci.layout=layout;VkPipeline pipeline;OK(vkCreateComputePipelines(d,0,1,&ci,0,&pipeline));
 VkCommandPoolCreateInfo cp{VK_STRUCTURE_TYPE_COMMAND_POOL_CREATE_INFO};VkCommandPool commands;OK(vkCreateCommandPool(d,&cp,0,&commands));VkCommandBufferAllocateInfo cb{VK_STRUCTURE_TYPE_COMMAND_BUFFER_ALLOCATE_INFO};cb.commandPool=commands;cb.commandBufferCount=1;VkCommandBuffer cmd;OK(vkAllocateCommandBuffers(d,&cb,&cmd));VkCommandBufferBeginInfo begin{VK_STRUCTURE_TYPE_COMMAND_BUFFER_BEGIN_INFO};OK(vkBeginCommandBuffer(cmd,&begin));vkCmdBindPipeline(cmd,VK_PIPELINE_BIND_POINT_COMPUTE,pipeline);vkCmdBindDescriptorSets(cmd,VK_PIPELINE_BIND_POINT_COMPUTE,layout,0,1,&ds,0,nullptr);vkCmdDispatch(cmd,8,1,1);OK(vkEndCommandBuffer(cmd));VkSubmitInfo submit{VK_STRUCTURE_TYPE_SUBMIT_INFO};submit.commandBufferCount=1;submit.pCommandBuffers=&cmd;
 std::mt19937 r(12);std::normal_distribution<float> noise;
 for(int l=0;l<=400;l++){
 ChannelOverlap::Input data{};data.valid=480;data.channels=8;
 for(int j=0;j<480;j++){data.pcm[j][0]=noise(r);data.pcm[j][1]=noise(r);data.pcm[j][2]=noise(r);if(j>=l)data.pcm[j][7]=.3f*data.pcm[j-l][1];}
 memcpy(ptr[0],&data,sizeof data);OK(vkQueueSubmit(q,1,&submit,0));OK(vkQueueWaitIdle(q));auto a=(unsigned*)ptr[1];assert((a[7]&4095)==unsigned(512+l)&&!a[0]&&!a[1]&&!a[2]);
 }
 puts("401 delay positions, eight tracks OK");
}
