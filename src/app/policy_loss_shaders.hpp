#pragma once
namespace curved {
// These functions are shared by the policy learners. Keep deliberately
// clipped behavior probabilities separate from supervised cross-entropy.
inline constexpr char binary_loss_shader[] = R"HLSL(
// Shader Model 5 has no log1p. For 0 <= x < 1/16, the alternating
// series through x^6 has relative truncation error below 1e-8.
float loss_log1p(float x) {
    if(x<.0625) return x*(1+x*(-.5+x*(1./3+x*(-.25+x*(.2-x/6)))));
    return log(1+x);
}
float binary_loss(float score,bool positive,out float gradient) {
    const float signedError=positive?-score:score;
    const float e=exp(-abs(signedError));
    gradient=(positive?-1.:1.)*(signedError>0?1.:e)/(1+e);
    return max(signedError,0)+loss_log1p(e);
}
)HLSL";

// Both learners store real scores and adjoints in Nodes.x and Grad.x.
// A pointer's 64 slots use the forward pass's mask sentinel, with None
// at index 64. The 32-action head uses an explicit mask and idle fallback.
inline constexpr char categorical_loss_shader[] = R"HLSL(
bool class_eligible(uint start,uint classes,uint mask,uint i) {
    if(classes==32) return ((mask==0?1u:mask)&(1u<<(i&31u)))!=0;
    return i==64 || Nodes[start+i].x!=-1e30;
}
// Omit exactly one maximum (also for ties). Its exponential is the
// implicit 1 in log1p. Recover its derivative from the other coordinates
// so even an almost certain choice retains the entire opposite tail.
// The optional entropy penalty uses logit differences, since the common
// log-normalizer cancels from log(p_i) - E[log(p)].
float categorical_loss(uint start,uint classes,uint mask,uint choice,
                       float scale,float entropyScale,bool backward) {
    uint peak=classes;
    float maximum=0;
    [loop] for(uint i=0;i<classes;++i) if(class_eligible(start,classes,mask,i)) {
        const float score=Nodes[start+i].x;
        if(peak==classes || score>maximum) { peak=i;maximum=score; }
    }
    float tail=0,weightedOffset=0;
    [loop] for(uint j=0;j<classes;++j) if(j!=peak && class_eligible(start,classes,mask,j)) {
        const float offset=Nodes[start+j].x-maximum;
        const float w=exp(offset);
        tail+=w;
        if(entropyScale!=0 && w>0) weightedOffset+=w*offset;
    }
    if(backward) {
        const float inv=1/(1+tail),mean=weightedOffset*inv;
        float others=0;
        [loop] for(uint k=0;k<classes;++k) if(k!=peak && class_eligible(start,classes,mask,k)) {
            const float offset=Nodes[start+k].x-maximum;
            const float p=exp(offset)*inv;
            // A non-peak probability is always <= 1/2.
            float g=scale*(p-(k==choice?1:0));
            if(entropyScale!=0 && p>0) g+=entropyScale*p*(offset-mean);
            Grad[start+k]=float2(g,0);
            others+=g;
        }
        Grad[start+peak]=float2(-others,0);
    }
    precise float gap=maximum-Nodes[start+choice].x;
    return gap+loss_log1p(tail);
}
)HLSL";
} // namespace curved
