// Additional operations on a server-pinned NATS delivery. No callback retains
// FFI handles or a borrowed payload past its synchronous invocation.
static void confirmed(natsMsg *msg,jsOptions &options){
  auto status=natsMsg_AckSync(msg,&options,nullptr);
  if(status!=NATS_OK)throw Error{"E_JETSTREAM_ACK_UNKNOWN","acknowledgment was not confirmed"};
}
nex_ffi_ref metadata(const nex_ffi_ref *args)const{
  auto &d=delivery(args[0]);
  auto msg=d.at(number(args[1]));
  jsMsgMetaData *raw=nullptr;
  checked(natsMsg_GetMetaData(&raw,msg));
  Owner<jsMsgMetaData,jsMsgMetaData_Destroy> meta(raw,jsMsgMetaData_Destroy);
  return list({int64_t(meta->Sequence.Stream),int64_t(meta->Sequence.Consumer),
               int64_t(meta->NumDelivered),int64_t(meta->NumPending)});
}
nex_ffi_ref header(const nex_ffi_ref *args)const{
  const char *val=nullptr;
  checked(natsMsgHeader_Get(delivery(args[0]).at(number(args[1])),text(args[2],128).c_str(),&val));
  nex_ffi_ref result;require(api.make_string(token,(const uint8_t*)val,std::string_view(val).size(),&result));
  return result;
}
nex_ffi_ref settle(const nex_ffi_ref *args)const{
  auto &d=delivery(args[0]);
  auto i=number(args[1]);auto msg=d.at(i);
  auto mode=text(args[2],16);
  auto delay=number(args[3]);
  if(delay<0 || delay>86400000 || (mode!="nak" && delay))
    throw Error{"E_JETSTREAM_ARGUMENT","unexpected redelivery delay"};
  auto t=deadline(args[4]);
  std::unique_lock guard(d.acknowledging,std::defer_lock);
  do poll();while(!guard.try_lock_for(std::chrono::milliseconds(std::min<int64_t>(20,t.remaining()))));
  if(d.acknowledged[i])throw Error{"E_JETSTREAM_SETTLED","already settled"};
  jsOptions opts;checked(jsOptions_Init(&opts));opts.Wait=t.remaining();
  if(mode=="ack")confirmed(msg,opts);
  else if(mode=="progress")checked(natsMsg_InProgress(msg,&opts));
  else if(mode=="term")checked(natsMsg_Term(msg,&opts));
  else if(mode=="nak")checked(delay?natsMsg_NakWithDelay(msg,delay,&opts):natsMsg_Nak(msg,&opts));
  else throw Error{"E_JETSTREAM_ARGUMENT","unknown disposition"};
  if(mode!="ack")checked(natsConnection_FlushTimeout(d.session.connection.get(),t.remaining()));
  d.acknowledged[i]=mode!="progress";
  return yes();
}
nex_ffi_ref consumer(const nex_ffi_ref *args)const{
  auto t=deadline(args[8]);
  auto stream=text(args[1],128),name=text(args[2],128),filter=text(args[3],256),mode=text(args[4],16);
  auto wait=number(args[5]),max=number(args[6]),pending=number(args[7]);
  Session session(granted(text(args[0],64)),t);
  jsOptions opts;checked(jsOptions_Init(&opts));opts.Wait=t.remaining();
  jsConsumerInfo *info=nullptr;
  if(mode=="get")checked(js_GetConsumerInfo(&info,session.jetstream.get(),stream.c_str(),name.c_str(),&opts,nullptr));
  else{
    if((mode!="add" && mode!="update") || wait<1 || wait>86400000 || max<1 || max>100000 || pending<1 || pending>65536)
      throw Error{"E_JETSTREAM_ARGUMENT","invalid consumer settings"};
    jsConsumerConfig cfg;checked(jsConsumerConfig_Init(&cfg));
    cfg.Durable=name.c_str();cfg.FilterSubject=filter.c_str();cfg.AckPolicy=js_AckExplicit;
    cfg.AckWait=wait*1000000;cfg.MaxDeliver=max;cfg.MaxAckPending=pending;
    checked((mode=="add"?js_AddConsumer:js_UpdateConsumer)(&info,session.jetstream.get(),stream.c_str(),&cfg,&opts,nullptr));
  }
  Owner<jsConsumerInfo,jsConsumerInfo_Destroy> keep(info,jsConsumerInfo_Destroy);
  return list({int64_t(info->AckFloor.Stream),info->NumAckPending,int64_t(info->NumPending),
    info->Config->AckWait/1000000,info->Config->MaxDeliver,info->Config->MaxAckPending});
}
nex_ffi_ref kv(const nex_ffi_ref *args,int op)const{
  auto t=deadline(args[op==1?5:op==2?3:4]);
  Session session(granted(text(args[0],64)),t);
  auto bucket=text(args[1],64);
  kvStore *raw=nullptr;
  if(op==0){
    kvConfig cfg;checked(kvConfig_Init(&cfg));
    auto ttl=number(args[2]),maximum=number(args[3]);
    if(ttl<0 || ttl>31536000000LL || maximum<1 || maximum>int64_t(maximumPayload))
      throw Error{"E_JETSTREAM_LIMIT","invalid KV TTL or size"};
    cfg.Bucket=bucket.c_str();cfg.TTL=ttl*1000000;cfg.MaxValueSize=int32_t(maximum);
    checked(js_CreateKeyValue(&raw,session.jetstream.get(),&cfg));
  }else checked(js_KeyValue(&raw,session.jetstream.get(),bucket.c_str()));
  Owner<kvStore,kvStore_Destroy> store(raw,kvStore_Destroy);
  if(!op)return yes();
  auto key=text(args[2],256);
  int64_t rev=op==1?number(args[4]):op==3?number(args[3]):0;
  if(rev<0)throw Error{"E_JETSTREAM_ARGUMENT","expected non-negative revision"};
  if(op==1){
    uint64_t n=0,next=0;
    require(api.byte_size(token,args[3],&n));
    if(n>maximumPayload)throw Error{"E_JETSTREAM_LIMIT","KV value exceeds 256 KiB"};
    const uint8_t *p;require(api.borrow_bytes(token,args[3],0,n,&p));
    checked(rev?kvStore_Update(&next,raw,key.c_str(),p,int(n),rev):kvStore_Put(&next,raw,key.c_str(),p,int(n)));
    if(next>INT64_MAX)throw Error{"E_JETSTREAM_LIMIT","invalid revision"};
    return integer(next);
  }
  kvEntry *e=nullptr;
  auto status=rev?kvStore_GetRevision(&e,raw,key.c_str(),rev):kvStore_Get(&e,raw,key.c_str());
  if(status==NATS_NOT_FOUND)throw Error{"E_JETSTREAM_NOT_FOUND","missing key or revision"};
  checked(status);
  Owner<kvEntry,kvEntry_Destroy> entry(e,kvEntry_Destroy);
  if(op==2){
    if(kvEntry_Revision(e)>INT64_MAX)throw Error{"E_JETSTREAM_LIMIT","invalid revision"};
    return integer(kvEntry_Revision(e));
  }
  auto n=kvEntry_ValueLen(e);
  if(n<0 || n>int(maximumPayload))throw Error{"E_JETSTREAM_LIMIT","KV value exceeds 256 KiB"};
  nex_ffi_ref v;
  require(api.make_bytes(token,(const uint8_t*)kvEntry_Value(e),n,&v));
  return v;
}
