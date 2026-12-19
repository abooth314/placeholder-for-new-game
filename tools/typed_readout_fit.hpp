#pragma once
#include "ai/policy_loss.hpp"
#include <algorithm>
#include <cmath>
#include <span>
#include <stdexcept>
#include <string>
#include <utility>
#include <vector>

namespace curved::readout_fit {
struct Sample {std::vector<double> x;double target=0,weight=1;};
struct Evaluation {double loss=0;std::vector<double> gradient;};
struct Result {std::vector<double> coefficients;double loss=0,max_gradient=0;unsigned iterations=0;};
inline double dot(std::span<const double> a,std::span<const double> b) {
    double result=0;for(unsigned i=0;i<a.size();++i)result+=a[i]*b[i];return result;
}
inline double logistic_gradient(double z,double target) {
    using combat_ai::policy_loss::binary_gradient;
    if(target==0 || target==1) return binary_gradient(z,target==1);
    // Direct evaluations can compare a soft score. The fitter admits only
    // binary labels. Factor the difference using the teacher's log-odds.
    const double delta=z-(std::log(target)-std::log1p(-target));
    const double scale=delta>=0?(1-target)*binary_gradient(z,false):target*binary_gradient(z,true);
    return scale*(-std::expm1(-std::abs(delta)));
}
inline Evaluation evaluate(std::span<const Sample> rows,std::span<const double> beta,double l2,bool logistic) {
    Evaluation result;result.gradient.resize(beta.size());
    for(const auto &row:rows) {
        const double z=dot(row.x,beta),error=z-row.target;
        result.loss+=row.weight*(logistic?(z>=0?(1-row.target)*z:-row.target*z)+std::log1p(std::exp(-std::abs(z))):.5*error*error);
        const double derivative=row.weight*(logistic?logistic_gradient(z,row.target):error);
        for(unsigned j=0;j<beta.size();++j)result.gradient[j]+=derivative*row.x[j];
    }
    result.loss/=rows.size();for(auto &g:result.gradient)g/=rows.size();
    for(unsigned j=1;j<beta.size();++j){result.loss+=.5*l2*beta[j]*beta[j];result.gradient[j]+=l2*beta[j];}
    return result;
}
inline Result fit(std::span<const Sample> rows,double l2,bool logistic) {
    if(rows.empty()||rows.front().x.empty()||!std::isfinite(l2)||l2<=0)throw std::invalid_argument("Invalid readout fit data or penalty");
    const auto width=rows.front().x.size();
    double positives=0,negatives=0;
    for(const auto &r:rows) {
        if(r.x.size()!=width||r.x[0]!=1||!std::isfinite(r.target)||!std::isfinite(r.weight)||r.weight<=0||
           !std::all_of(r.x.begin(),r.x.end(),[](double v){return std::isfinite(v);})||(logistic&&r.target!=0&&r.target!=1))
            throw std::invalid_argument("Invalid standardized readout row");
        positives+=r.weight*r.target;negatives+=r.weight*(1-r.target);
    }
    std::vector<double> beta(width);
    if(logistic){if(positives<=0||negatives<=0)throw std::invalid_argument("Logistic fit needs both classes");beta[0]=std::log(positives/negatives);}
    auto current=evaluate(rows,beta,l2,logistic);
    Result result;
    for(unsigned iteration=0;iteration<60;++iteration) {
        const auto largest=*std::max_element(current.gradient.begin(),current.gradient.end(),[](double a,double b){return std::abs(a)<std::abs(b);});
        result={beta,current.loss,std::abs(largest),iteration};
        if(result.max_gradient<1e-7)return result;
        // Exact lower-triangle Hessian, then Cholesky. L2 makes all slopes
        // positive definite; the observed intercept has nonzero curvature.
        std::vector<double> hessian(width*width);
        for(const auto &row:rows){const double z=dot(row.x,beta),p=z>=0?1/(1+std::exp(-z)):std::exp(z)/(1+std::exp(z));
            const double q=row.weight*(logistic?p*(1-p):1.)/rows.size();
            for(unsigned i=0;i<width;++i){const double factor=q*row.x[i];for(unsigned j=0;j<=i;++j)hessian[i*width+j]+=factor*row.x[j];}}
        for(unsigned i=1;i<width;++i)hessian[i*width+i]+=l2;
        for(unsigned i=0;i<width;++i)for(unsigned j=0;j<=i;++j){double value=hessian[i*width+j];
            for(unsigned k=0;k<j;++k)value-=hessian[i*width+k]*hessian[j*width+k];
            if(i==j){if(!std::isfinite(value)||value<=0)throw std::runtime_error("Readout Hessian is not positive definite");hessian[i*width+j]=std::sqrt(value);}
            else hessian[i*width+j]=value/hessian[j*width+j];}
        auto direction=current.gradient;
        for(unsigned i=0;i<width;++i){for(unsigned j=0;j<i;++j)direction[i]-=hessian[i*width+j]*direction[j];direction[i]/=hessian[i*width+i];}
        for(int i=static_cast<int>(width)-1;i>=0;--i){for(unsigned j=i+1;j<width;++j)direction[i]-=hessian[j*width+i]*direction[j];direction[i]/=hessian[i*width+i];}
        for(auto &d:direction)d=-d;
        const double slope=dot(current.gradient,direction);
        if(!std::isfinite(slope)||slope>=0)throw std::runtime_error("Readout Newton direction is not descending");
        double rate=1;std::vector<double> next(width);Evaluation proposed;bool accepted=false;
        for(unsigned search=0;search<40;++search){for(unsigned j=0;j<width;++j)next[j]=beta[j]+rate*direction[j];proposed=evaluate(rows,next,l2,logistic);
            if(std::isfinite(proposed.loss)&&proposed.loss<=current.loss+1e-4*rate*slope){accepted=true;break;}rate*=.5;}
        if(!accepted)throw std::runtime_error("Readout convex fit line search failed");
        beta=std::move(next);current=std::move(proposed);
    }
    throw std::runtime_error("Readout Newton fit did not reach gradient tolerance: "+std::to_string(result.max_gradient));
}
struct RawResult {
    Result standardized;
    std::vector<double> raw;
    double penalty=0;
    std::vector<std::pair<double,double>> penalty_trials;
};
struct ConstantResult {double intercept=0,weighted_positive=0,weighted_negative=0,projected_gradient=0,loss=0;};
// With only one observed eligible label, fit an intercept-only classifier.
// A half-count of each class keeps it finite; the scalar native bound remains.
inline ConstantResult fit_constant(std::span<const Sample> rows,double bound=8) {
    if(rows.empty()||rows.front().x.empty()||!std::isfinite(bound)||bound<=0)throw std::invalid_argument("Invalid constant request data");
    ConstantResult result;const double label=rows.front().target;
    if(label!=0&&label!=1)throw std::invalid_argument("Constant request needs binary labels");
    for(const auto &row:rows){if(row.target!=label||row.x.size()!=rows.front().x.size()||row.x[0]!=1||!std::isfinite(row.weight)||row.weight<=0||
        !std::all_of(row.x.begin(),row.x.end(),[](double x){return std::isfinite(x);}))throw std::invalid_argument("Mixed or invalid constant request labels");
        result.weighted_positive+=row.weight*row.target;result.weighted_negative+=row.weight*(1-row.target);}
    const double positive=result.weighted_positive+.5,negative=result.weighted_negative+.5;
    result.intercept=std::clamp(std::log(positive/negative),-bound,bound);
    const double gradient=(positive*combat_ai::policy_loss::binary_gradient(result.intercept,true)+
                           negative*combat_ai::policy_loss::binary_gradient(result.intercept,false))/rows.size();
    result.projected_gradient=std::abs((result.intercept==bound&&gradient<0)||(result.intercept==-bound&&gradient>0)?0:gradient);
    const double tail=std::log1p(std::exp(-std::abs(result.intercept)));
    result.loss=(positive*(std::max(-result.intercept,0.)+tail)+negative*(std::max(result.intercept,0.)+tail))/rows.size();
    return result;
}
// Each trial is selected only by the native coefficient bound. No validation
// labels or combat outcomes participate. Raw coordinates put the intercept first.
inline RawResult fit_raw(std::span<const Sample> rows,std::span<const double> mean,std::span<const double> scale,
                         double l2,bool logistic,bool adapt_to_bound=false,double bound=8) {
    if(rows.empty()||mean.size()!=rows.front().x.size()||scale.size()!=mean.size()||!std::isfinite(bound)||bound<=0||l2>10)
        throw std::invalid_argument("Invalid raw readout scaling or bound");
    for(unsigned j=1;j<mean.size();++j)if(!std::isfinite(mean[j])||!std::isfinite(scale[j])||scale[j]<=0)
        throw std::invalid_argument("Invalid raw readout feature scale");
    RawResult result;result.penalty=l2;
    for(;;){
        result.standardized=fit(rows,result.penalty,logistic);
        result.raw.resize(mean.size());result.raw[0]=result.standardized.coefficients[0];
        for(unsigned j=1;j<mean.size();++j){result.raw[j]=result.standardized.coefficients[j]/scale[j];result.raw[0]-=result.standardized.coefficients[j]*mean[j]/scale[j];}
        double maximum=0;for(double x:result.raw){if(!std::isfinite(x))throw std::runtime_error("Nonfinite raw readout conversion");maximum=std::max(maximum,std::abs(x));}
        result.penalty_trials.emplace_back(result.penalty,maximum);
        if(!adapt_to_bound||maximum<=bound)return result;
        if(result.penalty>=10)throw std::runtime_error("No readout penalty in the bounded training-only ladder admits native coefficients");
        result.penalty=std::min(10.,3*result.penalty);
    }
}
} // namespace curved::readout_fit
