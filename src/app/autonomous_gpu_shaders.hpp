#pragma once
namespace curved {
inline constexpr char autonomous_gpu_shader[] = R"HLSL(
Buffer<float> Inputs : register(t0);
StructuredBuffer<float2> Weights : register(t1);
Buffer<float> Replay : register(t2);
StructuredBuffer<float2> Average : register(t3);
RWStructuredBuffer<float2> Nodes : register(u0);
RWStructuredBuffer<float2> Grad : register(u1);
RWStructuredBuffer<float2> Candidate : register(u2);
RWBuffer<float> Output : register(u3);
RWStructuredBuffer<float2> CandidateAverage : register(u4);
cbuffer Constants : register(b0) {
    uint Begin, Count, Training, Operation;
    uint WeightOffset, InputOffset, OutputOffset, Columns;
    uint Rows, Activation, FirstWeight, WeightCount;
    uint Step, Role, SharedOnly, GrokfastMode;
    float Rate, EmaDecay, EmaGain, Reserved;
};
groupshared float2 Sums[64];
groupshared float Scores[64];
float2 cmul(float2 a,float2 b) { return float2(a.x*b.x-a.y*b.y,a.x*b.y+a.y*b.x); }
float2 conjugate(float2 a) { return float2(a.x,-a.y); }
float sigmoid(float x) { return 1/(1+exp(-clamp(x,-40,40))); }
float normalize_input(float x) { return isfinite(x) ? .5*sign(x)*log(abs(x)+sqrt(x*x+1)) : 0; }
float2 normalize_pair(float2 x) { return float2(normalize_input(x.x),normalize_input(x.y)); }
float2 gate(float2 z) { const float phase=.25*tanh(z.y); return sigmoid(z.x)*float2(cos(phase),sin(phase)); }
float2 gate_delta_output(float2 y,float2 dy) {
    const float magnitude=length(y), phase=atan2(y.y,y.x)/.25;
    return float2(dot(dy,y)*(1-magnitude),dot(dy,float2(-y.y,y.x))*.25*(1-phase*phase));
}
float2 gate_delta(float2 z,float2 dy) { return gate_delta_output(gate(z),dy); }
float2 activation(float2 z,uint kind) { return kind==1 ? tanh(z) : kind==2 ? gate(z) : z; }
float2 delta(uint frame,uint offset,uint kind) {
    const float2 y=Nodes[frame*NODE_COUNT+offset],dy=Grad[frame*NODE_COUNT+offset];
    return kind==1 ? dy*(1-y*y) : kind==2 ? gate_delta_output(y,dy) : dy;
}
float obs(uint frame,uint index) { return Training!=0 ? Replay[frame*REPLAY_FLOATS+index] : Inputs[frame*INPUT_FLOATS+index]; }
float2 object(uint frame,uint row,uint col) {
    const uint at=SELF_FLOATS+row*OBJECT_FLOATS+2*col;
    return normalize_pair(float2(obs(frame,at),obs(frame,at+1)));
}
float2 previous(uint frame,uint block,uint unit,bool cell) {
    const uint width=block==0?384:256,first=block==0?0:384;
    if (Training!=0 && frame>0) {
        const uint base=block==0?(cell?FAST_CELL:FAST_HIDDEN):(cell?SLOW_CELL:SLOW_HIDDEN);
        return Nodes[(frame-1)*NODE_COUNT+base+unit];
    }
    const uint at=(Training!=0?0:frame*INPUT_FLOATS)+OBSERVATION_FLOATS+2*(first+unit+(cell?640:0));
    return float2(Inputs[at],Inputs[at+1]);
}
void add_previous(uint frame,uint block,uint unit,bool cell,float2 value) {
    if (frame<=BURN_IN) return;
    const uint base=block==0?(cell?FAST_CELL:FAST_HIDDEN):(cell?SLOW_CELL:SLOW_HIDDEN);
    Grad[(frame-1)*NODE_COUNT+base+unit]+=value;
}
[numthreads(64,1,1)]
void Dense(uint3 group:SV_GroupID,uint lane:SV_GroupIndex) {
    const uint frame=Begin+group.x/Rows,row=group.x%Rows;
    const uint start=WeightOffset+row*(Columns+1);
    float2 sum=0;
    for(uint c=lane;c<Columns;c+=64) sum+=cmul(Weights[start+c],Nodes[frame*NODE_COUNT+InputOffset+c]);
    Sums[lane]=sum; GroupMemoryBarrierWithGroupSync();
    for(uint stride=32;stride>0;stride/=2) { if(lane<stride) Sums[lane]+=Sums[lane+stride]; GroupMemoryBarrierWithGroupSync(); }
    if(lane==0) Nodes[frame*NODE_COUNT+OutputOffset+row]=activation(Sums[0]+Weights[start+Columns],Activation);
}
[numthreads(64,1,1)]
void DenseBack(uint3 group:SV_GroupID,uint lane:SV_GroupIndex) {
    const uint frame=Begin+group.x/Columns,col=group.x%Columns;
    float2 sum=0;
    for(uint row=lane;row<Rows;row+=64)
        sum+=cmul(conjugate(Weights[WeightOffset+row*(Columns+1)+col]),delta(frame,OutputOffset+row,Activation));
    Sums[lane]=sum; GroupMemoryBarrierWithGroupSync();
    for(uint stride=32;stride>0;stride/=2) { if(lane<stride) Sums[lane]+=Sums[lane+stride]; GroupMemoryBarrierWithGroupSync(); }
    if(lane==0) Grad[frame*NODE_COUNT+InputOffset+col]+=Sums[0];
}
[numthreads(64,1,1)]
void AttentionRead(uint3 group:SV_GroupID,uint lane:SV_GroupIndex) {
    const uint frame=Begin+group.x/4,head=group.x%4,base=frame*NODE_COUNT;
    float value=-1e30;
    if(obs(frame,SELF_FLOATS+lane*OBJECT_FLOATS+PRESENT)>0) {
        value=0;
        for(uint c=0;c<32;++c) value+=dot(Nodes[base+QUERY+head*32+c],object(frame,lane,c))*.1767766953;
    }
    Scores[lane]=value; Sums[lane]=float2(value,0); GroupMemoryBarrierWithGroupSync();
    for(uint max_stride=32;max_stride>0;max_stride/=2) { if(lane<max_stride) Sums[lane].x=max(Sums[lane].x,Sums[lane+max_stride].x); GroupMemoryBarrierWithGroupSync(); }
    const float maximum=Sums[0].x;
    GroupMemoryBarrierWithGroupSync();
    const float a=value>-1e29?exp(value-maximum):0;
    Sums[lane]=float2(a,0); GroupMemoryBarrierWithGroupSync();
    for(uint sum_stride=32;sum_stride>0;sum_stride/=2) { if(lane<sum_stride) Sums[lane]+=Sums[lane+sum_stride]; GroupMemoryBarrierWithGroupSync(); }
    Scores[lane]=a/max(Sums[0].x,1e-20); Nodes[base+ATTENTION+head*64+lane]=float2(Scores[lane],0);
    GroupMemoryBarrierWithGroupSync();
    if(lane<32) {
        float2 pooled=0;
        for(uint r=0;r<64;++r) pooled+=Scores[r]*object(frame,r,lane);
        Nodes[base+POOL+head*32+lane]=pooled;
    }
}
[numthreads(64,1,1)]
void AttentionBack(uint3 group:SV_GroupID,uint lane:SV_GroupIndex) {
    const uint frame=Begin+group.x/4,head=group.x%4,base=frame*NODE_COUNT;
    float ds=0;
    for(uint c=0;c<32;++c) ds+=dot(Grad[base+POOL+head*32+c],object(frame,lane,c)-Nodes[base+POOL+head*32+c]);
    Scores[lane]=Nodes[base+ATTENTION+head*64+lane].x*ds;
    GroupMemoryBarrierWithGroupSync();
    if(lane<32) {
        float2 dq=0;
        for(uint r=0;r<64;++r) dq+=Scores[r]*object(frame,r,lane)*.1767766953;
        Grad[base+QUERY+head*32+lane]+=dq;
    }
}
[numthreads(64,1,1)]
void Forward(uint3 thread:SV_DispatchThreadID) {
    const uint frame=Begin+thread.x/Rows,i=thread.x%Rows,base=frame*NODE_COUNT;
    if(frame>=Begin+Count) return;
    if(Operation==0 && i<128) Nodes[base+RAW_SELF+i]=normalize_pair(float2(obs(frame,2*i),obs(frame,2*i+1)));
    if(Operation==1 && i<512) Nodes[base+OBSERVATION+i]=Nodes[base+(i<384?READ+i:SELF+i-384)];
    if(Operation==2 && i<768) Nodes[base+FAST_INPUT+i]=i<384?Nodes[base+ENCODED+i]:previous(frame,0,i-384,false);
    if(Operation==3 || Operation==5) {
        const uint block=Operation==3?0:1,n=block==0?384:256;
        const uint at=block==0?FAST_GATE:SLOW_GATE,cell=block==0?FAST_CELL:SLOW_CELL,hidden=block==0?FAST_HIDDEN:SLOW_HIDDEN;
        if(i<n) {
            if(Training!=0 && asuint(Replay[frame*REPLAY_FLOATS+ACTIVE])==0) {
                Nodes[base+cell+i]=previous(frame,block,i,true);
                Nodes[base+hidden+i]=previous(frame,block,i,false);
                return;
            }
            const float2 input_gate=gate(Nodes[base+at+i]),forget_gate=gate(Nodes[base+at+n+i]);
            const float2 cand=tanh(Nodes[base+at+2*n+i]),output_gate=gate(Nodes[base+at+3*n+i]);
            const float2 state=cmul(forget_gate,previous(frame,block,i,true))+cmul(input_gate,cand);
            Nodes[base+cell+i]=state; Nodes[base+hidden+i]=cmul(output_gate,tanh(state));
        }
    }
    if(Operation==4 && i<1024) Nodes[base+SLOW_INPUT+i]=i<384?Nodes[base+ENCODED+i]:i<768?Nodes[base+FAST_HIDDEN+i-384]:previous(frame,1,i-768,false);
    if(Operation==6 && i<1024) Nodes[base+JOIN+i]=Nodes[base+(i<384?ENCODED+i:i<768?FAST_HIDDEN+i-384:SLOW_HIDDEN+i-768)];
    if(Operation==7 && i<1408) Nodes[base+PRODUCT+i]=cmul(Nodes[base+UP+i],Nodes[base+GATE+i]);
    if(Operation==8 && i<384) Nodes[base+DECISION+i]=tanh(Nodes[base+PROJECT+i]+Nodes[base+ENCODED+i]);
    if(Operation==9 && i<130) {
        const uint h=i/65,row=i%65;
        float score=0;
        if(row==64) score=Nodes[base+POINTER+h*33+32].x;
        else if(obs(frame,SELF_FLOATS+row*OBJECT_FLOATS+PRESENT)<=0 ||
                obs(frame,SELF_FLOATS+row*OBJECT_FLOATS+(h==0?FOCUS_ELIGIBLE:GOAL_ELIGIBLE))<=0) score=-1e30;
        else for(uint c=0;c<32;++c) score+=dot(Nodes[base+POINTER+h*33+c],object(frame,row,c))*.1767766953;
        Nodes[base+POINTER_LOGITS+i]=float2(score,0);
    }
    if(Operation==10) {
        const uint dest=frame*OUTPUT_FLOATS;
        if(i<HEAD_ROWS) { const float2 v=Nodes[base+HEADS+i]; Output[dest+2*i]=v.x; Output[dest+2*i+1]=v.y; }
        if(i<130) Output[dest+2*HEAD_ROWS+i]=Nodes[base+POINTER_LOGITS+i].x;
        if(i<640) {
            const float2 h=Nodes[base+(i<384?FAST_HIDDEN+i:SLOW_HIDDEN+i-384)];
            const float2 c=Nodes[base+(i<384?FAST_CELL+i:SLOW_CELL+i-384)];
            Output[dest+2*HEAD_ROWS+130+2*i]=h.x; Output[dest+2*HEAD_ROWS+130+2*i+1]=h.y;
            Output[dest+2*HEAD_ROWS+130+1280+2*i]=c.x; Output[dest+2*HEAD_ROWS+130+1280+2*i+1]=c.y;
        }
    }
}
[numthreads(64,1,1)]
void Backward(uint3 thread:SV_DispatchThreadID) {
    const uint frame=Begin+thread.x/Rows,i=thread.x%Rows,base=frame*NODE_COUNT;
    if(frame>=Begin+Count) return;
    if(Operation==0 && i<66) {
        const uint h=i/33,c=i%33;
        float2 dq=0;
        if(c==32) dq.x=Grad[base+POINTER_LOGITS+h*65+64].x;
        else for(uint row=0;row<64;++row) dq+=Grad[base+POINTER_LOGITS+h*65+row].x*object(frame,row,c)*.1767766953;
        Grad[base+POINTER+i]+=dq;
    }
    if(Operation==1 && i<384) {
        const float2 y=Nodes[base+DECISION+i],dy=Grad[base+DECISION+i]*(1-y*y);
        Grad[base+PROJECT+i]+=dy; Grad[base+ENCODED+i]+=dy;
    }
    if(Operation==2 && i<1408) {
        const float2 d=Grad[base+PRODUCT+i];
        Grad[base+UP+i]+=cmul(d,conjugate(Nodes[base+GATE+i]));
        Grad[base+GATE+i]+=cmul(d,conjugate(Nodes[base+UP+i]));
    }
    if(Operation==3 && i<1024) Grad[base+(i<384?ENCODED+i:i<768?FAST_HIDDEN+i-384:SLOW_HIDDEN+i-768)]+=Grad[base+JOIN+i];
    if(Operation==4 || Operation==6) {
        const uint block=Operation==4?1:0,n=block==0?384:256;
        const uint at=block==0?FAST_GATE:SLOW_GATE,cell=block==0?FAST_CELL:SLOW_CELL,hidden=block==0?FAST_HIDDEN:SLOW_HIDDEN;
        if(i<n) {
            const float2 ig=gate(Nodes[base+at+i]),fg=gate(Nodes[base+at+n+i]);
            const float2 cand=tanh(Nodes[base+at+2*n+i]),og=gate(Nodes[base+at+3*n+i]);
            const float2 tc=tanh(Nodes[base+cell+i]),dh=Grad[base+hidden+i];
            const float2 dc=Grad[base+cell+i]+cmul(dh,conjugate(og))*(1-tc*tc);
            Grad[base+at+i]=gate_delta(Nodes[base+at+i],cmul(dc,conjugate(cand)));
            Grad[base+at+n+i]=gate_delta(Nodes[base+at+n+i],cmul(dc,conjugate(previous(frame,block,i,true))));
            Grad[base+at+2*n+i]=cmul(dc,conjugate(ig))*(1-cand*cand);
            Grad[base+at+3*n+i]=gate_delta(Nodes[base+at+3*n+i],cmul(dh,conjugate(tc)));
            add_previous(frame,block,i,true,cmul(dc,conjugate(fg)));
        }
    }
    if(Operation==5 && i<1024) {
        const float2 d=Grad[base+SLOW_INPUT+i];
        if(i<384) Grad[base+ENCODED+i]+=d;
        else if(i<768) Grad[base+FAST_HIDDEN+i-384]+=d;
        else add_previous(frame,1,i-768,false,d);
    }
    if(Operation==7 && i<768) {
        const float2 d=Grad[base+FAST_INPUT+i];
        if(i<384) Grad[base+ENCODED+i]+=d; else add_previous(frame,0,i-384,false,d);
    }
    if(Operation==8 && i<512) Grad[base+(i<384?READ+i:SELF+i-384)]+=Grad[base+OBSERVATION+i];
}
)HLSL";
inline constexpr char autonomous_gpu_training_shader[] = R"HLSL(
float policy_logp(uint t) {
    const uint base=t*NODE_COUNT,record=t*REPLAY_FLOATS;
    float logp=0;uint a=0;
    for(uint c=0;c<4;++c) {
        const float2 mean=Nodes[base+HEADS+c/2];
        const float d=(Replay[record+BEHAVIOR+c]-(c%2==0?mean.x:mean.y))/.35;
        logp+=-.5*d*d-.5*log(6.28318530718*.35*.35);
    }
    const uint mask=asuint(Replay[record+WEAPON_MASK]),selected=asuint(Replay[record+BEHAVIOR+6]);
    logp-=categorical_loss(base+HEADS+2,32,mask,min(selected,31),0,0,false);
    const uint buttons=asuint(Replay[record+TRIGGER_MASK]),chosen=asuint(Replay[record+BEHAVIOR+7]);
    for(a=0;a<TRIGGERS;++a) if((buttons&(1u<<a))!=0) {
        const float2 z=Nodes[base+HEADS+34+a];
        const float p=clamp(sigmoid(TRIGGER_SLOPE*(dot(z,z)-TRIGGER_THRESHOLD_SQUARED)),1e-6,1-1e-6);
        logp+=log((chosen&(1u<<a))!=0?p:1-p);
    }
    for(uint h=0;h<2;++h) if(h==0 || asuint(Replay[record+BEHAVIOR+10])!=0) {
        const uint choice=min(asuint(Replay[record+BEHAVIOR+8+h]),64);
        logp-=categorical_loss(base+POINTER_LOGITS+h*65,65,0,choice,0,0,false);
    }
    return logp;
}
// Separate behavior-cloning objective. Supervised rows have no importance
// ratio, advantage, return or value gradient; their log probability is unused.
float demonstration_loss(uint t) {
    const uint base=t*NODE_COUNT,record=t*REPLAY_FLOATS;float loss=0;
    for(uint c=0;c<4;++c) {
        const float mean=c%2==0?Nodes[base+HEADS+c/2].x:Nodes[base+HEADS+c/2].y;
        const float e=mean-Replay[record+BEHAVIOR+c],weight=c<2?1:.35;
        loss+=weight*(abs(e)<1?.5*e*e:abs(e)-.5);
        if(c%2==0) Grad[base+HEADS+c/2].x=weight*clamp(e,-1,1);
        else Grad[base+HEADS+c/2].y=weight*clamp(e,-1,1);
    }
    const uint mask=asuint(Replay[record+WEAPON_MASK]),chosen=asuint(Replay[record+BEHAVIOR+6]);
    const float weaponWeight=chosen==0?.2:1;
    loss+=weaponWeight*categorical_loss(base+HEADS+2,32,mask,min(chosen,31),weaponWeight,0,true);
    const uint buttons=asuint(Replay[record+TRIGGER_MASK]),selected=asuint(Replay[record+BEHAVIOR+7]);
    const float weight=.5/max(countbits(buttons),1);
    for(uint a=0;a<TRIGGERS;++a) if((buttons&(1u<<a))!=0) {
        const float2 z=Nodes[base+HEADS+34+a];
        const bool positive=(selected&(1u<<a))!=0;
        const float balance=positive?2:.25;
        float derivative;
        loss+=weight*balance*binary_loss(TRIGGER_SLOPE*(dot(z,z)-TRIGGER_THRESHOLD_SQUARED),positive,derivative);
        Grad[base+HEADS+34+a]=2*weight*balance*TRIGGER_SLOPE*derivative*z;
    }
    for(uint h=0;h<2;++h) if(h==0 || asuint(Replay[record+BEHAVIOR+10])!=0) {
        const uint pick=min(asuint(Replay[record+BEHAVIOR+8+h]),64);
        loss+=.5*categorical_loss(base+POINTER_LOGITS+h*65,65,0,pick,.5,0,true);
    }
    return loss;
}
[numthreads(1,1,1)]
void ActorCritic(uint3 id:SV_DispatchThreadID) {
    float nextTrace=Nodes[48*NODE_COUNT+HEADS+HEAD_ROWS-1].x;uint a=0;
    float count=0,rhoSum=0,minRho=1,logRatioSum=0,valueSum=0,targetSum=0,advantageSum=0,valueLoss=0,policyLoss=0;
    float rewardSum=0,positive=0,negative=0,clippedRatio=0,maxControlMean=0,buttonEntropy=0,buttonCount=0,logpSum=0;
    float demoSteps=0,demoLoss=0;
    for(int t=47;t>=16;--t) {
        const uint base=t*NODE_COUNT,record=t*REPLAY_FLOATS;
        if(asuint(Replay[record+ACTIVE])==0) { nextTrace=Nodes[base+HEADS+HEAD_ROWS-1].x; continue; }
        if(asuint(Replay[record+SUPERVISED])!=0) {
            demoSteps+=1;demoLoss+=demonstration_loss(t);
            nextTrace=Nodes[base+HEADS+HEAD_ROWS-1].x;continue;
        }
        const float value=Nodes[base+HEADS+HEAD_ROWS-1].x,nextValue=Nodes[(t+1)*NODE_COUNT+HEADS+HEAD_ROWS-1].x;
        const float logp=policy_logp(t),logRatio=logp-Replay[record+BEHAVIOR+4];
        const float ratio=exp(clamp(logRatio,-8,8)),rho=min(1,ratio);
        const float gamma=Replay[record+DISCOUNT],reward=Replay[record+REWARD];
        const float target=value+rho*(reward+gamma*nextValue-value)+gamma*min(1,ratio)*.95*(nextTrace-nextValue);
        const float advantage=clamp(reward+gamma*nextTrace-value,-3,3),pg=-rho*advantage;
        count+=1;rhoSum+=rho;minRho=min(minRho,rho);logRatioSum+=logRatio;valueSum+=value;targetSum+=target;
        advantageSum+=advantage;valueLoss+=.25*(value-target)*(value-target);policyLoss+=-rho*advantage*logp;
        rewardSum+=reward;positive+=reward>0?1:0;negative+=reward<0?1:0;clippedRatio+=abs(logRatio)>8?1:0;logpSum+=logp;
        nextTrace=target;
        Grad[base+HEADS+HEAD_ROWS-1]=float2(.5*clamp(value-target,-3,3),0);
        for(uint c=0;c<4;++c) {
            const float2 mean=Nodes[base+HEADS+c/2];
            maxControlMean=max(maxControlMean,abs(c%2==0?mean.x:mean.y));
            const float d=pg*(Replay[record+BEHAVIOR+c]-(c%2==0?mean.x:mean.y))/(.35*.35);
            if(c%2==0) Grad[base+HEADS+c/2].x=d; else Grad[base+HEADS+c/2].y=d;
        }
        const uint mask=asuint(Replay[record+WEAPON_MASK]),chosen=asuint(Replay[record+BEHAVIOR+6]);
        categorical_loss(base+HEADS+2,32,mask,min(chosen,31),-pg,.002,true);
        const uint buttons=asuint(Replay[record+TRIGGER_MASK]),selected=asuint(Replay[record+BEHAVIOR+7]);
        for(a=0;a<TRIGGERS;++a) if((buttons&(1u<<a))!=0) {
            const float2 z=Nodes[base+HEADS+34+a]; const float raw_p=sigmoid(TRIGGER_SLOPE*(dot(z,z)-TRIGGER_THRESHOLD_SQUARED));
            const float p=clamp(raw_p,1e-6,1-1e-6),probability_gradient=raw_p>1e-6 && raw_p<1-1e-6?TRIGGER_SLOPE:0;
            buttonEntropy+=-p*log(p)-(1-p)*log(1-p);buttonCount+=1;
            const float d=probability_gradient*(pg*(((selected&(1u<<a))!=0?1:0)-p)+.002*p*(1-p)*log(p/(1-p)));
            Grad[base+HEADS+34+a]=2*d*z;
        }
        for(uint h=0;h<2;++h) if(h==0 || asuint(Replay[record+BEHAVIOR+10])!=0) {
            const uint pick=min(asuint(Replay[record+BEHAVIOR+8+h]),64);
            categorical_loss(base+POINTER_LOGITS+h*65,65,0,pick,-pg,.002,true);
        }
    }
    // Observer-only readback; these values never feed the policy or gradients.
    const float divisor=max(count,1);
    Output[0]=count;Output[1]=rhoSum/divisor;Output[2]=minRho;Output[3]=logRatioSum/divisor;
    Output[4]=valueSum/divisor;Output[5]=targetSum/divisor;Output[6]=advantageSum/divisor;Output[7]=valueLoss/divisor;
    Output[8]=policyLoss/divisor;Output[9]=rewardSum/divisor;Output[10]=positive;Output[11]=negative;
    Output[12]=clippedRatio;Output[13]=maxControlMean;Output[14]=buttonEntropy/max(buttonCount,1);Output[15]=logpSum/divisor;
    Output[16]=demoSteps;Output[17]=demoLoss/max(demoSteps,1);
}
bool private_weight(uint index) {
    if(index>=HEAD_WEIGHT) return true;
    if(index>=RESIDUAL_WEIGHT && index<PROJECT_WEIGHT) return ((index-RESIDUAL_WEIGHT)%(1408*1025))/1025>=1024;
    if(index>=PROJECT_WEIGHT && index<HEAD_WEIGHT) return (index-PROJECT_WEIGHT)%1409>=1024 && (index-PROJECT_WEIGHT)%1409<1408;
    return false;
}
[numthreads(128,1,1)]
void Update(uint3 id:SV_DispatchThreadID) {
    const uint local=FirstWeight+id.x;
    if(local>=WeightCount) return;
    const uint row=local/(Columns+1),col=local%(Columns+1),index=WeightOffset+local;
    float2 gradient=0;float count=0;
    for(uint t=16;t<48;++t) {
        if(asuint(Replay[t*REPLAY_FLOATS+ACTIVE])==0) continue;
        const float2 dy=delta(t,OutputOffset+row,Activation);
        gradient+=col==Columns?dy:cmul(dy,conjugate(Nodes[t*NODE_COUNT+InputOffset+col]));
        count+=1;
    }
    gradient/=max(count,1);gradient/=max(1,length(gradient));
    if(GrokfastMode!=0) {
        const float2 average=GrokfastMode==1?gradient:EmaDecay*Average[index]+(1-EmaDecay)*gradient;
        CandidateAverage[index]=average;
        gradient+=EmaGain*average;
    }
    const float2 result=Weights[index]-Rate*gradient;
    Candidate[index]=result;
}
[numthreads(128,1,1)]
void CopyShared(uint3 id:SV_DispatchThreadID) {
    const uint index=FirstWeight+id.x;
    if(index>=PARAMETERS) return;
    if(SharedOnly==0 || !private_weight(index)) Candidate[index]=Weights[index];
}
)HLSL";
}
