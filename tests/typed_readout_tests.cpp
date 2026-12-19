#include "../tools/typed_readout_fit.hpp"
#include <iostream>
#include <array>
using namespace curved::readout_fit;
void require(bool condition,const char *message){if(!condition)throw std::runtime_error(message);}
int main(){try{
    for(double z:{40.,80.,500.}){
        const auto correct=evaluate(std::array{Sample{{1.},1,1}},std::array{z},0,true);
        const auto other=evaluate(std::array{Sample{{1.},0,1}},std::array{-z},0,true);
        const double e=std::exp(-z);
        require(correct.loss>0 && std::abs(correct.gradient[0]/e+1)<1e-12 &&
                other.gradient[0]==-correct.gradient[0] && other.loss==correct.loss,
                "A confident readout lost its binary tail");
    }
    for(double z:{-1e-20,0.,1e-20}){
        const auto soft=evaluate(std::array{Sample{{1.},.5,1}},std::array{z},0,true);
        require(std::abs(soft.gradient[0]-.25*z)<=1e-14*std::abs(z),"Soft readout gradient lost a small difference");
    }
    std::vector<Sample> regression;
    for(int x=-1;x<=1;++x)for(int y=-1;y<=1;++y)regression.push_back({{1.,double(x),double(y)},.7+2*x-3*y,1});
    const auto ridge=fit(regression,.1,false);const double shrink=(2./3)/(2./3+.1);
    require(std::abs(ridge.coefficients[0]-.7)<1e-6&&std::abs(ridge.coefficients[1]-2*shrink)<1e-6&&std::abs(ridge.coefficients[2]+3*shrink)<1e-6,"Ridge differs from independent analytic optimum");
    std::vector<Sample> correlated;
    for(int x=-1;x<=1;++x)for(int z=-1;z<=1;++z){const int y=2*x+z;correlated.push_back({{1.,double(x),double(y)},.7+2*x-3*y,1});}
    const auto coupled=fit(correlated,.1,false);const double a=2./3+.1,b=4./3,c=10./3+.1,u=-8./3,v=-22./3,det=a*c-b*b;
    require(std::abs(coupled.coefficients[0]-.7)<1e-6&&std::abs(coupled.coefficients[1]-(c*u-b*v)/det)<1e-5&&std::abs(coupled.coefficients[2]-(a*v-b*u)/det)<1e-5,"Correlated ridge differs from independent matrix inverse");
    std::vector<Sample> binary;
    for(int x:{-2,-1,1,2})for(int y:{-2,-1,1,2})binary.push_back({{1.,double(x),double(y)},x>0?1.:0.,1});
    const auto logistic=fit(binary,.03,true);
    double low=0,high=20;
    for(unsigned k=0;k<100;++k){const double a=(low+high)*.5;double derivative=.03*a;for(int x:{-2,-1,1,2})derivative+=.25*x*(1/(1+std::exp(-a*x))-(x>0?1.:0.));if(derivative>0)high=a;else low=a;}
    require(std::abs(logistic.coefficients[0])<1e-6&&std::abs(logistic.coefficients[2])<1e-6&&std::abs(logistic.coefficients[1]-(low+high)*.5)<1e-5,"Logistic fit differs from independent symmetric optimum");
    std::vector<Sample> weighted;for(unsigned i=0;i<10;++i)weighted.push_back({{1.,0.,0.},i<5?1.:0.,i<5?1.:.125});
    const auto prior=fit(weighted,.01,true);require(std::abs(prior.coefficients[0]-std::log(8.))<1e-6&&prior.coefficients[1]==0&&prior.coefficients[2]==0,"Weighted request fit differs from analytic intercept optimum");
    auto test=logistic.coefficients;test[0]=.17;test[2]=-.11;const auto evaluated=evaluate(binary,test,.03,true);
    for(unsigned j=0;j<test.size();++j){const double original=test[j],eps=1e-5;test[j]=original+eps;const double plus=evaluate(binary,test,.03,true).loss;test[j]=original-eps;const double minus=evaluate(binary,test,.03,true).loss;test[j]=original;require(std::abs((plus-minus)/(2*eps)-evaluated.gradient[j])<1e-7,"Readout objective gradient finite difference failed");}
    const std::vector<Sample> large{{{1.,-1.},-20.,1},{{1.,1.},20.,1}};
    const std::array<double,2> zero_mean{0,0},unit_scale{1,1};
    const auto bounded=fit_raw(large,zero_mean,unit_scale,.01,false,true);
    require(std::abs(bounded.penalty-2.43)<1e-10&&bounded.penalty_trials.size()==6&&std::abs(bounded.raw[1]-20/(1+2.43))<1e-7&&std::abs(bounded.raw[0])<1e-7,"Bound-aware penalty differs from independent analytic ridge ladder");
    const std::array<double,2> shifted_mean{0,100};bool impossible=false;
    try{(void)fit_raw(large,shifted_mean,unit_scale,.01,false,true);}catch(const std::runtime_error&){impossible=true;}
    require(impossible,"Infeasible raw intercept bound was silently relaxed");
    std::vector<Sample> constant(10,{{1.,.7},1,1});const auto constant_positive=fit_constant(constant);
    require(std::abs(constant_positive.intercept-std::log(21.))<1e-12&&constant_positive.projected_gradient<1e-12,"Positive constant prior differs from independent scalar optimum");
    for(auto &sample:constant){sample.target=0;sample.weight=.125;}
    const auto constant_negative=fit_constant(constant);
    require(std::abs(constant_negative.intercept-std::log(.5/1.75))<1e-12&&constant_negative.projected_gradient<1e-12,"Weighted negative constant prior differs from scalar optimum");
    constant.assign(4000,{{1.,0.},1,1});const auto capped=fit_constant(constant);
    require(capped.intercept==8&&capped.projected_gradient==0,"Constant request did not honor the constrained scalar optimum");
    constant[0].target=0;bool mixed=false;try{(void)fit_constant(constant);}catch(const std::invalid_argument&){mixed=true;}
    require(mixed,"Constant request fit accepted mixed classes");
    std::cout<<"Analytic ridge, independent logistic optimum, finite differences and raw-coordinate bounds passed\n";return 0;
}catch(const std::exception &e){std::cerr<<e.what()<<'\n';return 1;}}
