#pragma once
namespace curved {
inline constexpr char typed_gpu_training_shader[] = R"HLSL(
float policy_logp(uint frame) {
    const uint base=frame*NODE_COUNT,record=frame*REPLAY_FLOATS;
    float result=0;
    for(uint i=0;i<4;++i) {
        const float error=(Replay[record+BEHAVIOR+i]-Nodes[base+HEAD_NODE+i].x)/.35;
        result+=-.5*error*error-log(.35*2.50662827463);
    }
    const uint mask=asuint(Replay[record+MASK_OFFSET]),selected=asuint(Replay[record+BEHAVIOR+6]);
    for(uint request=0;request<REQUESTS;++request) if((mask&(1u<<request))!=0) {
        const float p=clamp(sigmoid(Nodes[base+HEAD_NODE+4+request].x),1e-6,1-1e-6);
        result+=log((selected&(1u<<request))!=0?p:1-p);
    }
    for(uint head=0;head<2;++head) if(head==0 || asuint(Replay[record+BEHAVIOR+9])!=0) {
        const uint selectedIndex=min(asuint(Replay[record+BEHAVIOR+7+head]),64);
        result-=categorical_loss(base+POINTER_LOGITS+head*65,65,0,selectedIndex,0,0,false);
    }
    return result;
}
float supervised_loss(uint frame) {
    const uint base=frame*NODE_COUNT,record=frame*REPLAY_FLOATS;float loss=0;
    for(uint i=0;i<(DEMONSTRATION_BOW_ONLY!=0?0:DEMONSTRATION_AIM_ONLY!=0?2:4);++i) {
        const float error=Nodes[base+HEAD_NODE+i].x-Replay[record+BEHAVIOR+i];
        const float weight=i<2?LOOK_LOSS_WEIGHT:1;
        loss+=.5*weight*error*error;Grad[base+HEAD_NODE+i].x+=weight*error;
    }
    if(DEMONSTRATION_AIM_ONLY!=0) return loss;
    const uint mask=asuint(Replay[record+MASK_OFFSET]),selected=asuint(Replay[record+BEHAVIOR+6]);
    for(uint request=0;request<REQUESTS;++request) if((mask&(1u<<request))!=0) {
        const float logit=Nodes[base+HEAD_NODE+4+request].x;
        const bool positive=(selected&(1u<<request))!=0;
        // Canonical requests replace the old categorical action head as well
        // as its buttons. Preserve rare positive commits against the many
        // necessary hold/cooldown labels (the legacy objective used 8:1).
        const float balance=positive?1:.125;
        float derivative;
        loss+=balance*binary_loss(logit,positive,derivative);
        Grad[base+HEAD_NODE+4+request].x+=balance*derivative;
    }
    for(uint head=0;head<2;++head) if(head==0 || asuint(Replay[record+BEHAVIOR+9])!=0) {
        const uint selectedIndex=min(asuint(Replay[record+BEHAVIOR+7+head]),64);
        loss+=categorical_loss(base+POINTER_LOGITS+head*65,65,0,selectedIndex,1,0,true);
    }
    return loss;
}
[numthreads(1,1,1)]
void ActorCritic(uint3 id:SV_DispatchThreadID) {
    float count=0,rhoSum=0,minRho=1,logRatioSum=0,valueSum=0,targetSum=0,advantageSum=0,valueLoss=0,policyLoss=0;
    float rewardSum=0,positive=0,negative=0,clippedRatio=0,maxControlMean=0,entropy=0,buttonCount=0,logpSum=0;
    float demoSteps=0,demoLoss=0;
    for(uint sequence=0;sequence<Count;++sequence) {
    const uint sequenceBegin=sequence*SEQUENCE_STEPS;
    float nextTrace=Nodes[(sequenceBegin+BURN_IN+LearningRows)*NODE_COUNT+HEAD_NODE+HEAD_ROWS-1].x;
    for(int local=BURN_IN+LearningRows-1;local>=BURN_IN;--local) {
        const uint t=sequenceBegin+local;
        const uint base=t*NODE_COUNT,record=t*REPLAY_FLOATS;
        if(!active(t)) { nextTrace=Nodes[base+HEAD_NODE+HEAD_ROWS-1].x;continue; }
        if(asuint(Replay[record+SUPERVISED])!=0) {
            demoSteps+=1;demoLoss+=supervised_loss(t);nextTrace=Nodes[base+HEAD_NODE+HEAD_ROWS-1].x;continue;
        }
        const float value=Nodes[base+HEAD_NODE+HEAD_ROWS-1].x,nextValue=Nodes[(t+1)*NODE_COUNT+HEAD_NODE+HEAD_ROWS-1].x;
        const float logp=policy_logp(t),logRatio=logp-Replay[record+BEHAVIOR+4];
        const float ratio=exp(clamp(logRatio,-8,8)),rho=min(1,ratio);
        const float gamma=Replay[record+DISCOUNT],reward=Replay[record+REWARD];
        const float target=value+rho*(reward+gamma*nextValue-value)+gamma*min(1,ratio)*.95*(nextTrace-nextValue);
        const float advantage=clamp(reward+gamma*nextTrace-value,-3,3),pg=-rho*advantage;
        count+=1;rhoSum+=rho;minRho=min(minRho,rho);logRatioSum+=logRatio;valueSum+=value;targetSum+=target;
        advantageSum+=advantage;valueLoss+=.25*(value-target)*(value-target);policyLoss+=-rho*advantage*logp;
        rewardSum+=reward;positive+=reward>0?1:0;negative+=reward<0?1:0;clippedRatio+=abs(logRatio)>8?1:0;logpSum+=logp;
        nextTrace=target;Grad[base+HEAD_NODE+HEAD_ROWS-1].x=.5*clamp(value-target,-3,3);
        for(uint i=0;i<4;++i) {
            const float mean=Nodes[base+HEAD_NODE+i].x;maxControlMean=max(maxControlMean,abs(mean));
            Grad[base+HEAD_NODE+i].x=pg*(Replay[record+BEHAVIOR+i]-mean)/(.35*.35);
        }
        const uint mask=asuint(Replay[record+MASK_OFFSET]),selected=asuint(Replay[record+BEHAVIOR+6]);
        for(uint request=0;request<REQUESTS;++request) if((mask&(1u<<request))!=0) {
            const float raw=sigmoid(Nodes[base+HEAD_NODE+4+request].x),p=clamp(raw,1e-6,1-1e-6);
            entropy+=-p*log(p)-(1-p)*log(1-p);buttonCount+=1;
            const float derivative=raw>1e-6 && raw<1-1e-6?1:0;
            Grad[base+HEAD_NODE+4+request].x=derivative*(pg*(((selected&(1u<<request))!=0?1:0)-p)+.002*p*(1-p)*log(p/(1-p)));
        }
        for(uint head=0;head<2;++head) if(head==0 || asuint(Replay[record+BEHAVIOR+9])!=0) {
            const uint selectedIndex=min(asuint(Replay[record+BEHAVIOR+7+head]),64);
            categorical_loss(base+POINTER_LOGITS+head*65,65,0,selectedIndex,-pg,.002,true);
        }
    }
    }
    const float denom=max(count,1);
    Output[0]=count;Output[1]=rhoSum/denom;Output[2]=minRho;Output[3]=logRatioSum/denom;
    Output[4]=valueSum/denom;Output[5]=targetSum/denom;Output[6]=advantageSum/denom;Output[7]=valueLoss/denom;
    Output[8]=policyLoss/denom;Output[9]=rewardSum;Output[10]=positive;Output[11]=negative;
    Output[12]=clippedRatio/denom;Output[13]=maxControlMean;Output[14]=entropy/max(buttonCount,1);Output[15]=logpSum/denom;
    Output[16]=demoSteps;Output[17]=demoLoss/max(demoSteps,1);
}
[numthreads(128,1,1)]
void ObserveFeatureMean(uint3 thread:SV_DispatchThreadID) {
    const uint col=thread.x;if(col>=Columns) return;
    float2 sum=0;
    for(uint sequence=0;sequence<Count;++sequence) for(uint position=BURN_IN;position<BURN_IN+LearningRows;++position) { const uint t=sequence*SEQUENCE_STEPS+position;if(active(t)) sum+=Nodes[t*NODE_COUNT+InputOffset+col]; }
    CandidateFeatureMean[FeatureMeanOffset+col]=PriorFraction*FeatureMean[FeatureMeanOffset+col]+NewInverse*sum;
}
[numthreads(64,1,1)]
void ShiftCenteredBias(uint3 group:SV_GroupID,uint lane:SV_GroupIndex) {
    const uint row=group.x,start=WeightOffset+row*(Columns+1);
    const bool real=Kind==2 || (Kind==1 && row<3*WIDTH);float2 correction=0;
    for(uint col=lane;col<Columns;col+=64) {
        const float2 delta=Candidate[start+col]-Weights[start+col],mean=CandidateFeatureMean[FeatureMeanOffset+col];
        correction+=real?float2(dot(delta,mean),0):cmul(delta,mean);
    }
    Sums[lane]=correction;GroupMemoryBarrierWithGroupSync();
    for(uint stride=32;stride>0;stride/=2) { if(lane<stride) Sums[lane]+=Sums[lane+stride];GroupMemoryBarrierWithGroupSync(); }
    if(lane==0) {
#if defined(LAB_MATRIX_OPTIMIZERS) && LAB_MATRIX_OPTIMIZERS
        const float2 shifted=Candidate[start+Columns]-Sums[0];
        const bool rawCoreBias=Kind==0 || Kind==1;
        Candidate[start+Columns]=all(isfinite(shifted))?
            (rawCoreBias?shifted:clamp(shifted,-8.,8.)):asfloat(uint2(0x7fc00000u,0x7fc00000u));
#else
        Candidate[start+Columns]-=Sums[0];
#endif
    }
}
[numthreads(128,1,1)]
void Update(uint3 thread:SV_DispatchThreadID) {
    const uint local=FirstWeight+thread.x;
    if(local>=WeightCount) return;
    const uint index=WeightOffset+local;
    float2 gradient=0,biasGradient=0;float count=0;
    const uint row=Operation!=0?0:local/(Columns+1),col=Operation!=0?0:local%(Columns+1);
    // Separate bow/targeting acquisition from an already learned aim function.
    // Candidate state starts as an exact copy; frozen weights/moments stay so.
    if(DEMONSTRATION_BOW_ONLY!=0 && (Operation!=0 || Kind<2 || (Kind==2 && row<4))) return;
    const bool valueRow=Operation==0 && Kind==2 && row==HEAD_ROWS-1;
    // Candidate buffers start as copies of accepted state. A purely supervised
    // batch owns neither a value gradient nor a value optimizer step.
    if(valueRow && Output[0]==0 && Output[16]>0) return;
    for(uint sequence=0;sequence<Count;++sequence) for(uint position=BURN_IN;position<BURN_IN+LearningRows;++position) { const uint t=sequence*SEQUENCE_STEPS+position;if(active(t)) {
        count+=1;
        if(Operation!=0) gradient+=Grad[t*NODE_COUNT+CLOCK_GRADIENT];
        else {
            const float2 dy=layer_delta(t,row);const bool real=Kind==2 || (Kind==1 && row<3*WIDTH);
            biasGradient+=real?float2(dy.x,0):dy;
            if(col==Columns) gradient+=real?float2(dy.x,0):dy;
            else {
                const float2 x=Nodes[t*NODE_COUNT+InputOffset+col];
                gradient+=real?dy.x*x:cmul(dy,conjugate(x));
            }
        }
    }
    }
    gradient/=max(count,1);biasGradient/=max(count,1);
    if(Operation==0 && (Kind<2 || (Kind==2 && CENTER_REAL_HEADS!=0)) && col<Columns) {
        const float2 mean=CandidateFeatureMean[FeatureMeanOffset+col];
        gradient-=(Kind==2 || (Kind==1 && row<3*WIDTH))?biasGradient.x*mean:cmul(biasGradient,conjugate(mean));
    }
    gradient/=max(1,length(gradient));
    if(GrokfastMode!=0) {
        // Low bits retain accepted-only EMA initialization. Bit2 selects the
        // complementary high-pass residual over training updates, not input
        // phases or temporal frequencies within an observation sequence.
#if defined(LAB_MATRIX_OPTIMIZERS) && LAB_MATRIX_OPTIMIZERS
        const bool firstAverage=(GrokfastMode&3)==1 || (valueRow && ValueStep==1);
        const float2 average=firstAverage?gradient:EmaDecay*Average[index]+(1-EmaDecay)*gradient;
#else
        const float2 average=(GrokfastMode&3)==1?gradient:EmaDecay*Average[index]+(1-EmaDecay)*gradient;
#endif
        CandidateAverage[index]=average;
        gradient+=EmaGain*((GrokfastMode&4)!=0?gradient-average:average);
    }
    const float2 mean=Beta1*AdamMean[index]+(1-Beta1)*gradient;
    const float2 variance=Beta2*AdamVariance[index]+(1-Beta2)*gradient*gradient;
    CandidateMean[index]=mean;CandidateVariance[index]=variance;
    const float correction1=valueRow?1/(1-pow(Beta1,(float)ValueStep)):InverseBias1;
    const float correction2=valueRow?1/(1-pow(Beta2,(float)ValueStep)):InverseBias2;
    const float2 proposed=Weights[index]-Rate*(mean*correction1)/(sqrt(variance*correction2)+Epsilon);
#if defined(LAB_MATRIX_OPTIMIZERS) && LAB_MATRIX_OPTIMIZERS
    // The lab validator permits finite raw core biases, but bounds every
    // other real component. Projection preserves valid saturated parents.
    // NaN must bypass projection: finite1e30 is valid for a raw core bias.
    const bool rawCoreBias=Operation==0 && (Kind==0 || Kind==1) && col==Columns;
    Candidate[index]=all(isfinite(proposed))?
        (rawCoreBias?proposed:clamp(proposed,-8.,8.)):asfloat(uint2(0x7fc00000u,0x7fc00000u));
#else
    Candidate[index]=all(isfinite(proposed))?proposed:float2(1e30,1e30);
#endif
}
)HLSL";
} // namespace curved
