#pragma once
namespace curved {
inline constexpr char typed_gpu_shader[] = R"HLSL(
Buffer<float> Inputs : register(t0);
StructuredBuffer<float2> Weights : register(t1);
Buffer<float> Replay : register(t2);
StructuredBuffer<float2> Average : register(t3);
StructuredBuffer<float2> AdamMean : register(t4);
StructuredBuffer<float2> AdamVariance : register(t5);
StructuredBuffer<float2> FeatureMean : register(t6);
RWStructuredBuffer<float2> Nodes : register(u0);
RWStructuredBuffer<float2> Grad : register(u1);
RWStructuredBuffer<float2> Candidate : register(u2);
RWBuffer<float> Output : register(u3);
RWStructuredBuffer<float2> CandidateAverage : register(u4);
RWStructuredBuffer<float2> CandidateMean : register(u5);
RWStructuredBuffer<float2> CandidateVariance : register(u6);
RWStructuredBuffer<float2> CandidateFeatureMean : register(u7);
cbuffer Constants : register(b0) {
    uint Begin,Count,Training,Operation;
    uint WeightOffset,InputOffset,OutputOffset,Columns;
    uint Rows,Kind,FirstWeight,WeightCount;
    uint Stage,PreOffset,GrokfastMode,ValueStep;
    float Rate,EmaDecay,EmaGain,Epsilon;
    float Beta1,Beta2,InverseBias1,InverseBias2;
    uint FeatureMeanOffset,LearningRows;
    float PriorFraction,NewInverse;
};
groupshared float2 Sums[64];
float2 cmul(float2 a,float2 b) { return float2(a.x*b.x-a.y*b.y,a.x*b.y+a.y*b.x); }
float2 conjugate(float2 a) { return float2(a.x,-a.y); }
float radial_tanh(float radius) {
    // D3D's tanh lowering can overflow for large, finite LSTM cells. Use
    // the equivalent decaying exponential in its tail, retaining the same
    // activation, phase and radial derivative without an inf/inf quotient.
    if(radius<8) return tanh(radius);
    const float e=exp(-2*radius);return (1-e)/(1+e);
}
float2 expose_cell(float2 z) {
    const float r=length(z);
    return z*(r>1e-6?radial_tanh(r)/r:1-r*r/3);
}
float2 expose_cell_back(float2 z,float2 dy) {
    const float r=length(z),r2=dot(z,z),t=radial_tanh(r),a=r>1e-4?t/r:1-r2/3;
    const float b=r>1e-4?((1-t*t)*r-t)/(r*r*r):-2./3.;
    return a*dy+b*dot(z,dy)*z;
}
float sigmoid(float x) { return x>=0?1/(1+exp(-x)):exp(x)/(1+exp(x)); }
float memory_gate(float x) { return sigmoid(x); }
float memory_gate_back(float x) { const float s=sigmoid(x);return s*(1-s); }
uint group_kind(uint row,uint width) {
#if defined(DENSE_MATRIX_DISTRIBUTIONS) && DENSE_MATRIX_DISTRIBUTIONS
    return lab_matrix_group_kind(row,PreOffset);
#elif defined(DENSE_CUSTOM_COUNTS) && DENSE_CUSTOM_COUNTS
    // The native generator validates one Dense768 and emits exact integer ends.
    // Both forward activation and its derivative use this same row assignment.
    if(row<DENSE_END_RADIAL) return 1;
    if(row<DENSE_END_SILU) return 2;
    if(row<DENSE_END_CRELU) return 3;
    if(row<DENSE_END_CARDIOID) return 4;
    return 0;
#else
    if(DENSE_MASK!=0) {
        const uint total=((DENSE_MASK&1)!=0?2:0)+((DENSE_MASK&2)!=0?2:0)+((DENSE_MASK&4)!=0?2:0)+((DENSE_MASK&8)!=0?1:0)+((DENSE_MASK&16)!=0?1:0);
        uint cumulative=0;
        if((DENSE_MASK&1)!=0) {cumulative+=2;if(row<width*cumulative/total) return 1;}
        if((DENSE_MASK&2)!=0) {cumulative+=2;if(row<width*cumulative/total) return 2;}
        if((DENSE_MASK&4)!=0) {cumulative+=2;if(row<width*cumulative/total) return 3;}
        if((DENSE_MASK&8)!=0) {cumulative+=1;if(row<width*cumulative/total) return 4;}
        return 0;
    }
    if(DENSE_ACTIVATION!=5) return DENSE_ACTIVATION;
    return row<width/4?1:row<width/2?2:row<3*width/4?3:row<7*width/8?4:0;
#endif
}
float2 activate(float2 z,uint kind) {
    const float r=length(z);
    if(kind==1) return z*(r>1e-6?radial_tanh(r)/r:1-r*r/3);
    if(kind==2) return z*float2(sigmoid(z.x),sigmoid(z.y));
    if(kind==3) return max(z,0);
    if(kind==4) return .5*(1+z.x*rsqrt(dot(z,z)+1e-8))*z;
    return z;
}
float2 activate_back(float2 z,float2 dy,uint kind) {
    const float r2=dot(z,z),r=sqrt(r2);
    if(kind==1) {
        const float t=radial_tanh(r),a=r>1e-4?t/r:1-r2/3;
        const float b=r>1e-4?((1-t*t)*r-t)/(r*r*r):-2./3.;
        return a*dy+b*dot(z,dy)*z;
    }
    if(kind==2) { const float2 s=float2(sigmoid(z.x),sigmoid(z.y));return dy*(s+z*s*(1-s)); }
    if(kind==3) return dy*float2(z.x>0?1:0,z.y>0?1:0);
    if(kind==4) {
        const float inv=rsqrt(r2+1e-8),inv3=inv*inv*inv,scale=.5*(1+z.x*inv);
        return scale*dy+.5*dot(z,dy)*float2(inv-z.x*z.x*inv3,-z.x*z.y*inv3);
    }
    return dy;
}
float obs(uint frame,uint index) { return Training!=0?Replay[frame*REPLAY_FLOATS+index]:Inputs[frame*INPUT_FLOATS+index]; }
bool active(uint frame) { return Training==0 || asuint(Replay[frame*REPLAY_FLOATS+ACTIVE])!=0; }
float2 previous(uint frame,uint stage,uint unit,bool cell) {
    if(Training!=0 && frame%SEQUENCE_STEPS>0) return Nodes[(frame-1)*NODE_COUNT+(cell?StageCell[stage]:StageHidden[stage])+unit];
    const uint offset=(Training!=0?(frame/SEQUENCE_STEPS)*INPUT_FLOATS:frame*INPUT_FLOATS)+MEMORY_OFFSET+2*(stage*WIDTH+unit+(cell?STATE_CELLS:0));
    return float2(Inputs[offset],Inputs[offset+1]);
}
void add_previous(uint frame,uint stage,uint unit,bool cell,float2 value) {
    if(frame%SEQUENCE_STEPS>BURN_IN) Grad[(frame-1)*NODE_COUNT+(cell?StageCell[stage]:StageHidden[stage])+unit]+=value;
}
float previous_phase(uint frame,uint clock) {
    if(Training!=0 && frame%SEQUENCE_STEPS>0) return Nodes[(frame-1)*NODE_COUNT+CLOCK_NODE+clock].x;
    return Inputs[(Training!=0?(frame/SEQUENCE_STEPS)*INPUT_FLOATS:frame*INPUT_FLOATS)+MEMORY_OFFSET+4*STATE_CELLS+clock];
}
float period(float theta) { return FIXED_CLOCKS!=0?1:2+30*sigmoid(theta); }
float time_gate(float phase) { const float q=.5*(1+cos(6.28318530718*phase));return CLOCK_LEAK+(1-CLOCK_LEAK)*q*q; }
float time_gate_back(float phase) {
    const float a=6.28318530718*phase,q=.5*(1+cos(a));return -6.28318530718*(1-CLOCK_LEAK)*q*sin(a);
}
float2 layer_delta(uint frame,uint row) {
    const float2 dy=Grad[frame*NODE_COUNT+OutputOffset+row];
    return Kind==0?activate_back(Nodes[frame*NODE_COUNT+PreOffset+row],dy,group_kind(row,Rows)):dy;
}
[numthreads(64,1,1)]
void Dense(uint3 group:SV_GroupID,uint lane:SV_GroupIndex) {
    const uint frame=Begin+group.x/Rows,row=group.x%Rows,start=WeightOffset+row*(Columns+1);
    const bool real=Kind==2 || (Kind==1 && row<3*WIDTH);
    float2 sum=0;
    for(uint c=lane;c<Columns;c+=64) {
        const float2 w=Weights[start+c],x=Nodes[frame*NODE_COUNT+InputOffset+c];
        sum+=real?float2(dot(w,x),0):cmul(w,x);
    }
    Sums[lane]=sum;GroupMemoryBarrierWithGroupSync();
    for(uint stride=32;stride>0;stride/=2) { if(lane<stride) Sums[lane]+=Sums[lane+stride];GroupMemoryBarrierWithGroupSync(); }
    if(lane==0) {
        float2 z=Sums[0]+Weights[start+Columns];if(real) z.y=0;
        Nodes[frame*NODE_COUNT+PreOffset+row]=z;
        Nodes[frame*NODE_COUNT+OutputOffset+row]=Kind==0?activate(z,group_kind(row,Rows)):z;
    }
}
[numthreads(64,1,1)]
void DenseBack(uint3 group:SV_GroupID,uint lane:SV_GroupIndex) {
    const uint frame=Begin+group.x/Columns,col=group.x%Columns;
    float2 sum=0;
    for(uint row=lane;row<Rows;row+=64) {
        const float2 w=Weights[WeightOffset+row*(Columns+1)+col],dy=layer_delta(frame,row);
        sum+=(Kind==2 || (Kind==1 && row<3*WIDTH))?w*dy.x:cmul(conjugate(w),dy);
    }
    Sums[lane]=sum;GroupMemoryBarrierWithGroupSync();
    for(uint stride=32;stride>0;stride/=2) { if(lane<stride) Sums[lane]+=Sums[lane+stride];GroupMemoryBarrierWithGroupSync(); }
    if(lane==0) Grad[frame*NODE_COUNT+InputOffset+col]+=Sums[0];
}
[numthreads(64,1,1)]
void Forward(uint3 thread:SV_DispatchThreadID) {
    const uint frame=Begin+thread.x/Rows,i=thread.x%Rows,base=frame*NODE_COUNT;
    if(frame>=Begin+Count) return;
    if(Operation==0 && i<INPUT_COLUMNS) Nodes[base+i]=float2(obs(frame,2*i),obs(frame,2*i+1));
    if(Operation==1 && i<2) {
        const float theta=i==0?Weights[CLOCK_WEIGHT].x:Weights[CLOCK_WEIGHT].y;
        const float phase=FIXED_CLOCKS!=0?previous_phase(frame,i):frac(previous_phase(frame,i)+(active(frame)?1/period(theta):0));
        Nodes[base+CLOCK_NODE+i]=float2(phase,active(frame)?(FIXED_CLOCKS!=0?1:time_gate(phase)):0);
    }
    if(Operation==2) {
        const uint width=StageDenseWidth[Stage];
        if(i<width+WIDTH) Nodes[base+StageInput[Stage]+i]=i<width?Nodes[base+StageDense[Stage]+i]:previous(frame,Stage,i-width,false);
    }
    if(Operation==3 && i<WIDTH) {
        const uint g=StageGate[Stage];const float2 oldc=previous(frame,Stage,i,true),oldh=previous(frame,Stage,i,false);
        float2 ch=oldc,hh=oldh;
        float k=0;
        if(active(frame)) {
            const float ig=memory_gate(Nodes[base+g+i].x),fg=memory_gate(Nodes[base+g+WIDTH+i].x),og=memory_gate(Nodes[base+g+2*WIDTH+i].x);
            const float2 candidate=expose_cell(Nodes[base+g+3*WIDTH+i]);
            ch=fg*oldc+ig*candidate;hh=og*expose_cell(ch);
            k=(CLOCK_COUNT==0 || Stage==0)?1:Nodes[base+CLOCK_NODE+Stage-1].y;
        }
        Nodes[base+StageCellCandidate[Stage]+i]=ch;Nodes[base+StageHiddenCandidate[Stage]+i]=hh;
        Nodes[base+StageCell[Stage]+i]=k*ch+(1-k)*oldc;
        Nodes[base+StageHidden[Stage]+i]=k*hh+(1-k)*oldh;
    }
    if(Operation==4 && i<130) {
        const uint h=i/65,row=i%65;float score=0;
        if(row==64) score=Nodes[base+POINTER_NODE+h*(OBJECT_COLUMNS+1)+OBJECT_COLUMNS].x;
        else if((asuint(obs(frame,FLAGS_OFFSET+row))&(h==0?1u:2u))==0) score=-1e30;
        else for(uint c=0;c<OBJECT_COLUMNS;++c)
            score+=dot(Nodes[base+POINTER_NODE+h*(OBJECT_COLUMNS+1)+c],Nodes[base+SELF_COLUMNS+row*OBJECT_COLUMNS+c])*POINTER_SCALE;
        Nodes[base+POINTER_LOGITS+i]=float2(score,0);
    }
    if(Operation==5) {
        const uint dest=frame*OUTPUT_FLOATS;
        if(i<HEAD_ROWS) Output[dest+i]=Nodes[base+HEAD_NODE+i].x;
        if(i<130) Output[dest+HEAD_ROWS+i]=Nodes[base+POINTER_LOGITS+i].x;
        if(i<STATE_CELLS) {
            const uint stage=i/WIDTH,unit=i%WIDTH;
            float2 h=0,c=0;
            if(i<ACTIVE_STATE_CELLS) {h=Nodes[base+StageHidden[stage]+unit];c=Nodes[base+StageCell[stage]+unit];}
            Output[dest+156+2*i]=h.x;Output[dest+156+2*i+1]=h.y;
            Output[dest+156+2*STATE_CELLS+2*i]=c.x;Output[dest+156+2*STATE_CELLS+2*i+1]=c.y;
        }
        if(i<2) {
            Output[dest+156+4*STATE_CELLS+i]=CLOCK_COUNT!=0?Nodes[base+CLOCK_NODE+i].x:0;
            Output[dest+156+STATE_FLOATS+i]=CLOCK_COUNT!=0?period(i==0?Weights[CLOCK_WEIGHT].x:Weights[CLOCK_WEIGHT].y):0;
            Output[dest+156+STATE_FLOATS+2+i]=CLOCK_COUNT!=0?Nodes[base+CLOCK_NODE+i].y:0;
        }
    }
}
[numthreads(64,1,1)]
void Backward(uint3 thread:SV_DispatchThreadID) {
    const uint frame=Begin+thread.x/Rows,i=thread.x%Rows,base=frame*NODE_COUNT;
    if(frame>=Begin+Count) return;
    if(Operation==0 && i<POINTER_ROWS) {
        const uint h=i/(OBJECT_COLUMNS+1),c=i%(OBJECT_COLUMNS+1);float2 sum=0;
        if(c==OBJECT_COLUMNS) sum.x=Grad[base+POINTER_LOGITS+h*65+64].x;
        else for(uint row=0;row<64;++row) sum+=Grad[base+POINTER_LOGITS+h*65+row].x*Nodes[base+SELF_COLUMNS+row*OBJECT_COLUMNS+c]*POINTER_SCALE;
        Grad[base+POINTER_NODE+i]+=sum;
    }
    if(Operation==1 && i<WIDTH) {
        const float2 dh=Grad[base+StageHidden[Stage]+i],dc=Grad[base+StageCell[Stage]+i];
        if(!active(frame)) {
            add_previous(frame,Stage,i,false,dh);add_previous(frame,Stage,i,true,dc);
            Grad[base+StageHiddenCandidate[Stage]+i]=0;return;
        }
        const uint g=StageGate[Stage];
        const float ig=memory_gate(Nodes[base+g+i].x),fg=memory_gate(Nodes[base+g+WIDTH+i].x),og=memory_gate(Nodes[base+g+2*WIDTH+i].x);
        const float2 z=Nodes[base+g+3*WIDTH+i],candidate=expose_cell(z);
        const float2 ch=Nodes[base+StageCellCandidate[Stage]+i],hh=Nodes[base+StageHiddenCandidate[Stage]+i];
        const float2 oldc=previous(frame,Stage,i,true),oldh=previous(frame,Stage,i,false);
        const float k=(CLOCK_COUNT==0 || Stage==0)?1:Nodes[base+CLOCK_NODE+Stage-1].y;
        const float2 dhat=k*dh,dchat=k*dc+expose_cell_back(ch,og*dhat);
        Grad[base+g+i]=float2(dot(dchat,candidate)*memory_gate_back(Nodes[base+g+i].x),0);
        Grad[base+g+WIDTH+i]=float2(dot(dchat,oldc)*memory_gate_back(Nodes[base+g+WIDTH+i].x),0);
        Grad[base+g+2*WIDTH+i]=float2(dot(dhat,expose_cell(ch))*memory_gate_back(Nodes[base+g+2*WIDTH+i].x),0);
        Grad[base+g+3*WIDTH+i]=expose_cell_back(z,ig*dchat);
        add_previous(frame,Stage,i,true,(1-k)*dc+fg*dchat);
        add_previous(frame,Stage,i,false,(1-k)*dh);
        Grad[base+StageHiddenCandidate[Stage]+i]=float2(dot(dc,ch-oldc)+dot(dh,hh-oldh),0);
    }
    if(Operation==2 && i<StageDenseWidth[Stage]+WIDTH) {
        const uint width=StageDenseWidth[Stage];const float2 dy=Grad[base+StageInput[Stage]+i];
        if(i<width) Grad[base+StageDense[Stage]+i]+=dy;
        else add_previous(frame,Stage,i-width,false,dy);
    }
}
[numthreads(64,1,1)]
void ClockBack(uint lane:SV_GroupIndex) {
    const uint frame=Begin,base=frame*NODE_COUNT;float value=0;
    for(uint i=lane;i<WIDTH;i+=64) value+=Grad[base+StageHiddenCandidate[Stage]+i].x;
    Sums[lane]=float2(value,0);GroupMemoryBarrierWithGroupSync();
    for(uint stride=32;stride>0;stride/=2) { if(lane<stride) Sums[lane]+=Sums[lane+stride];GroupMemoryBarrierWithGroupSync(); }
    if(lane==0) {
        const uint clock=Stage-1;const float2 clockState=Nodes[base+CLOCK_NODE+clock];
        const float dp=Grad[base+CLOCK_NODE+clock].x+(active(frame)?Sums[0].x*time_gate_back(clockState.x):0);
        if(frame%SEQUENCE_STEPS>BURN_IN) Grad[(frame-1)*NODE_COUNT+CLOCK_NODE+clock].x+=dp;
        const float theta=clock==0?Weights[CLOCK_WEIGHT].x:Weights[CLOCK_WEIGHT].y,s=sigmoid(theta),tau=period(theta);
        const float dtheta=active(frame)?-dp*30*s*(1-s)/(tau*tau):0;
        Grad[base+CLOCK_GRADIENT]+=clock==0?float2(dtheta,0):float2(0,dtheta);
    }
}
)HLSL";
} // namespace curved
