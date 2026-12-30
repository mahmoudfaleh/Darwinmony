// User authentication from HarmonyOS 7.0.0.130 on: its service no longer asks the driver user_auth_host, it calls a program of the security chip by itself (libteec, a3a7796f-d071-475b-918b-6e0c71316069).
// The work behind it has stayed the same, so chip/teec.c hands these calls to the same engine that the driver runs for the systems before. Here only the numbers and the places of the values are translated;
// the places were read from the system's own packing functions, the names are those of OpenHarmony's IUserAuthEngine. The answer to every command stands at the head of the third block, 0 is success.
#include <cstring>
#include <map>
#include <mutex>
#include <sys/stat.h>
#include "v4_1/user_auth_interface_service.h"
#include "hdf_base.h"
using namespace OHOS::HDI::UserAuth; using namespace OHOS::HDI::UserAuth::V4_0; using std::string; using std::vector;
extern "C" V4_1::IUserAuthInterface*UserAuthInterfaceImplGetInstance(void);

namespace {
enum { SUCCESS=0, GENERAL_ERROR=2, TIMEOUT=4, NOT_SUPPORTED=5, BUSY=7, BAD_PARAMETERS=8, NO_PERMISSION=1005 };
template<class T,int N> struct List{ T v[N]; uint32_t n; };
typedef List<uint8_t,1024> Bytes; typedef List<uint8_t,64> Secret; struct Udid{ char s[64]; }; struct Challenge{ uint8_t v[32]; }; struct UserType{ int32_t user,type; };
struct Base{ int32_t user; uint32_t trust,hint; uint8_t challenge[32]; };
struct Enrolled{ uint64_t id; int32_t type; };
struct Credential{ uint64_t id,executor,place; int32_t type; uint32_t matcher,hint; int32_t sub; uint8_t abandoned; int64_t valid,rest; };
struct Schedule{ uint64_t id; List<uint64_t,40> places; int32_t type; uint32_t matcher; int32_t mode; List<uint64_t,2> executors; List<Bytes,2> messages; };
struct Send{ uint64_t executor; int32_t command; List<uint8_t,512> text; };
struct Result{ int32_t result,lockout,left; List<Send,10> messages; Bytes token; Secret secret; int32_t user; uint64_t credential; int64_t expires; Bytes remote; uint8_t again; uint32_t trust; };
struct State{ uint64_t digest; uint16_t count; };
struct User{ uint64_t secure; int32_t sub; List<Enrolled,10> enrolled; };
struct ExtUser{ int32_t user; User info; };
typedef List<Credential,40> Credentials;
struct Common{ int32_t result; uint8_t broken; uint64_t events[861]; };

struct AddIn{ int32_t type,role; uint32_t hint,matcher; int32_t level; uint32_t acl; uint8_t key[32]; Udid device; Bytes remote; }; struct AddOut{ uint64_t index; uint8_t key[32]; List<uint64_t,200> places; };
struct ResultIn{ int32_t user; Bytes text; }; struct EnrollOut{ uint64_t credential; Credential old; Secret secret,before; Bytes token; };
struct DeleteIn{ int32_t user; uint64_t credential; Bytes token; }; struct DeleteOut{ int32_t what; Schedule schedule; Credentials gone; };
struct UserOut{ Credentials gone; Secret secret; };
struct AuthResultIn{ uint64_t context; uint8_t flag; Bytes text; }; struct AuthResultOut{ Result r; State s; };
struct StatusIn{ int32_t user,type; uint32_t trust; };
struct ValidIn{ int32_t user; List<int32_t,10> types; uint32_t trust; };
struct AuthIn{ uint64_t context; Base base; int32_t type,intent; uint8_t verified; Udid collector; uint8_t expired_is_fine,callers[3],wants_secret,more[6]; List<uint64_t,40> credentials; uint64_t rest; };
struct EnrollIn{ Bytes token; int32_t type; uint32_t hint; int32_t user,kind,sub; Bytes more; int32_t rest; };
struct ReuseIn{ Base base; List<int32_t,10> types; uint64_t since; int32_t mode; }; struct ReuseOut{ int32_t type; Bytes token; State s; };
struct RemoteIn{ Udid peer; Bytes text; };
struct SignedIn{ List<int32_t,10> types; int32_t role; Udid peer; };
struct ConfigIn{ int32_t type; int64_t period; uint8_t on; int32_t other; List<int32_t,32> users; List<int32_t,10> types; };
struct TokenIn{ Bytes token; uint64_t since; }; struct TokenOut{ uint32_t version; int32_t user; uint8_t challenge[32]; uint64_t time; uint32_t trust; int32_t type,mode; uint32_t level; int32_t kind; uint64_t secure,enrolled,credential; Udid collector,verifier; Secret secret; };
#define SIZE(t,n) static_assert(sizeof(t)==n)
SIZE(Credentials,2568); SIZE(Schedule,2440); SIZE(User,184); SIZE(ExtUser,192); SIZE(Common,6896); SIZE(AddIn,1148); SIZE(AddOut,1648); SIZE(ResultIn,1032); SIZE(EnrollOut,1240); SIZE(DeleteIn,1048); SIZE(DeleteOut,5016); SIZE(UserOut,2640); SIZE(AuthResultIn,1040); SIZE(Result,7464); SIZE(AuthResultOut,7480);
SIZE(ValidIn,52); SIZE(AuthIn,472); SIZE(EnrollIn,2080); SIZE(ReuseIn,104); SIZE(ReuseOut,1048); SIZE(RemoteIn,1092); SIZE(SignedIn,112); SIZE(ConfigIn,200); SIZE(TokenIn,1040); SIZE(TokenOut,296); static_assert(offsetof(AuthIn,expired_is_fine)==125&&offsetof(AuthIn,wants_secret)==129&&offsetof(AuthIn,credentials)==136&&offsetof(Result,token)==5304&&offsetof(Result,again)==7452);

// A list that does not fit is an error, never cut short: half a token would be refused later, and nobody would know why
struct Bad{};
template<class T,int N> vector<T> get(const List<T,N>&l){ if(l.n>N)throw Bad(); return vector<T>(l.v,l.v+l.n); }
template<class T,int N> void put(List<T,N>&l,const vector<T>&v){ if(v.size()>N)throw Bad(); l.n=v.size(); if(l.n)memcpy(l.v,v.data(),l.n*sizeof(T)); }
template<class T,int N,class S,class F> void each(List<T,N>&l,const vector<S>&v,F f){ if(v.size()>N)throw Bad(); l.n=v.size(); for(uint32_t i=0;i<l.n;i++)f(l.v[i],v[i]); }
string get(const Udid&u){ const void*e=memchr(u.s,0,64); return string(u.s,e?(const char*)e-u.s:64); }
void put(Udid&u,const string&s){ if(s.size()>64)throw Bad(); memcpy(u.s,s.data(),s.size()); }
template<int N> void raw(uint8_t(&o)[N],const vector<uint8_t>&v){ if(v.size()!=N)throw Bad(); memcpy(o,v.data(),N); }
void put(Credential&o,const CredentialInfo&c){ o={c.credentialId,c.executorIndex,c.templateId,c.authType,c.executorMatcher,c.executorSensorHint,c.authSubType,c.isAbandoned,c.validityPeriod,0}; }
void put(Credentials&o,const vector<CredentialInfo>&v){ each(o,v,[](Credential&a,const CredentialInfo&b){ put(a,b); }); }
void put(List<Enrolled,10>&o,const vector<EnrolledInfo>&v){ each(o,v,[](Enrolled&a,const EnrolledInfo&b){ a={b.enrolledId,b.authType}; }); }
void put(Schedule&o,const ScheduleInfo&s){ o.id=s.scheduleId; put(o.places,s.templateIds); o.type=s.authType; o.matcher=s.executorMatcher; o.mode=s.scheduleMode; put(o.executors,s.executorIndexes); each(o.messages,s.executorMessages,[](Bytes&a,const vector<uint8_t>&b){ put(a,b); }); }
void put(State&o,const EnrolledState&s){ o={s.credentialDigest,s.credentialCount}; }
void put(Result&o,const AuthResultInfo&r,uint32_t trust){ o.result=r.result; o.lockout=r.lockoutDuration; o.left=r.remainAttempts; each(o.messages,r.msgs,[](Send&a,const ExecutorSendMsg&b){ a.executor=b.executorIndex; a.command=b.commandId; put(a.text,b.msg); });
  put(o.token,r.token); put(o.secret,r.rootSecret); o.user=r.userId; o.credential=r.credentialId; o.expires=r.pinExpiredInfo; put(o.remote,r.remoteAuthResultMsg); o.again=r.reEnrollFlag; o.trust=trust; }
AuthParamBase get(const Base&b){ AuthParamBase p{}; p.userId=b.user; p.authTrustLevel=b.trust; p.executorSensorHint=b.hint; p.challenge.assign(b.challenge,b.challenge+32); return p; }
// the numbers of OpenHarmony's HdfCodeToResult: what the engine says is already the service's own, only the driver framework's errors are not
int32_t code(int32_t r){ if(r>=0)return r; switch(r){ case HDF_ERR_INVALID_PARAM: return BAD_PARAMETERS; case HDF_ERR_NOT_SUPPORT: return NOT_SUPPORTED; case HDF_ERR_TIMEOUT: return TIMEOUT; case HDF_ERR_DEVICE_BUSY: return BUSY; case HDF_ERR_NOPERM: return NO_PERMISSION; default: return GENERAL_ERROR; } }

// What a running authentication was asked for and the engine does not remember: the trust level, which the service now wants back with the result, and whether the one who asks may have the secret that opens the user's storage
struct Asked{ uint32_t trust; bool secret; }; std::mutex lock; std::map<uint64_t,Asked> asked;
V4_1::IUserAuthInterface*engine(){ static V4_1::IUserAuthInterface*e=nullptr; if(!e){ for(const char*d:{"/data/chipset","/data/chipset/el1","/data/chipset/el1/public","/data/chipset/el1/public/userauth"})mkdir(d,0711); e=UserAuthInterfaceImplGetInstance(); } return e; }

int32_t run(uint32_t command,const void*in,uint32_t nin,void*out,uint32_t nout){ auto*e=engine(); if(!e)return GENERAL_ERROR; int32_t r;
#define IN(t) if(!in||nin!=sizeof(t))throw Bad(); auto&i=*(const t*)in
#define OUT(t) if(!out||nout!=sizeof(t))throw Bad(); auto&o=*(t*)out; memset(out,0,nout)
#define TRY(x) if((r=code(x)))return r
  switch(command){
  case 1:{ IN(Udid); return code(e->Init(get(i))); }
  case 2:{ IN(AddIn); OUT(AddOut); ExecutorRegisterInfo x{i.type,i.role,i.hint,i.matcher,i.level,i.acl,vector<uint8_t>(i.key,i.key+32),get(i.device),get(i.remote)}; vector<uint8_t> k; vector<uint64_t> t; TRY(e->AddExecutor(x,o.index,k,t)); raw(o.key,k); put(o.places,t); return 0; }
  case 3:{ IN(uint64_t); return code(e->DeleteExecutor(i)); }
  case 4:{ IN(int32_t); OUT(Challenge); vector<uint8_t> c; TRY(e->OpenSession(i,c)); raw(o.v,c); return 0; }
  case 5:{ IN(int32_t); return code(e->CloseSession(i)); }
  case 6:{ IN(ResultIn); OUT(EnrollOut); EnrollResultInfo x{}; TRY(e->UpdateEnrollmentResult(i.user,get(i.text),x)); o.credential=x.credentialId; put(o.old,x.oldInfo); put(o.secret,x.rootSecret); put(o.before,x.oldRootSecret); put(o.token,x.authToken); return 0; }
  case 7:{ IN(int32_t); return code(e->CancelEnrollment(i)); }
  case 8:{ IN(DeleteIn); OUT(DeleteOut); CredentialOperateResult x{}; TRY(e->DeleteCredential(i.user,i.credential,get(i.token),x)); o.what=x.operateType; put(o.schedule,x.scheduleInfo); put(o.gone,x.credentialInfos); return 0; }
  case 9:{ IN(UserType); OUT(Credentials); vector<CredentialInfo> v; TRY(e->GetCredential(i.user,i.type,v)); put(o,v); return 0; }
  case 10:{ IN(int32_t); OUT(User); vector<EnrolledInfo> v; TRY(e->GetUserInfo(i,o.secure,o.sub,v)); put(o.enrolled,v); return 0; }
  case 11:{ IN(ResultIn); OUT(UserOut); vector<CredentialInfo> v; vector<uint8_t> s; TRY(e->DeleteUser(i.user,get(i.text),v,s)); put(o.gone,v); put(o.secret,s); return 0; }
  case 12:{ IN(int32_t); OUT(Credentials); vector<CredentialInfo> v; TRY(e->EnforceDeleteUser(i,v)); put(o,v); return 0; }
  case 13:{ IN(AuthResultIn); OUT(AuthResultOut); AuthResultInfo x{}; EnrolledState s{}; auto a=asked.find(i.context); Asked q=a==asked.end()?Asked{0,false}:a->second; TRY(e->UpdateAuthenticationResult(i.context,get(i.text),x,s)); if(x.result==0)asked.erase(i.context); if(!q.secret)x.rootSecret.clear(); put(o.r,x,q.trust); put(o.s,s); return 0; }
  case 14:{ IN(uint64_t); asked.erase(i); return code(e->CancelAuthentication(i)); }
  case 15:{ IN(StatusIn); int32_t c=GENERAL_ERROR; TRY(e->GetAvailableStatus(i.user,i.type,i.trust,c)); return code(c); }
  case 16:{ IN(ValidIn); typedef List<int32_t,10> Types; OUT(Types); vector<int32_t> v; TRY(e->GetValidSolution(i.user,get(i.types),i.trust,v)); put(o,v); return 0; }
  case 17:{ IN(AuthIn); typedef List<Schedule,2> Schedules; OUT(Schedules); V4_1::AuthParamExt p{}; p.baseParam=get(i.base); if(i.expired_is_fine)p.baseParam.callerName=string("settings"); p.authType=i.type; p.authIntent=i.intent; p.isOsAccountVerified=i.verified; p.collectorUdid=get(i.collector); p.credentialIdList=get(i.credentials); // the engine knows by the caller's name that an old PIN may still be used to set a new one; the service has already looked
    vector<ScheduleInfo> v; TRY(e->BeginAuthenticationExt(i.context,p,v)); each(o,v,[](Schedule&a,const ScheduleInfo&b){ put(a,b); }); if(asked.size()>256)asked.clear(); asked[i.context]={i.base.trust,i.wants_secret!=0}; return 0; }
  case 18:{ IN(EnrollIn); OUT(Schedule); V4_1::EnrollParamExt p{}; p.authType=i.type; p.executorSensorHint=i.hint; p.userId=i.user; p.userType=i.kind; p.authSubType=i.sub; ScheduleInfo s{}; TRY(e->BeginEnrollmentExt(get(i.token),p,s)); put(o,s); return 0; }
  case 20:{ typedef List<ExtUser,32> Users; OUT(Users); vector<ExtUserInfo> v; TRY(e->GetAllExtUserInfo(v)); each(o,v,[](ExtUser&a,const ExtUserInfo&b){ a.user=b.userId; a.info.secure=b.userInfo.secureUid; a.info.sub=b.userInfo.pinSubType; put(a.info.enrolled,b.userInfo.enrolledInfos); }); return 0; }
  case 21:{ IN(UserType); OUT(State); EnrolledState s{}; TRY(e->GetEnrolledState(i.user,i.type,s)); put(o,s); return 0; }
  case 22:{ IN(ReuseIn); OUT(ReuseOut); ReuseUnlockParam p{}; p.baseParam=get(i.base); p.authTypes=get(i.types); p.reuseUnlockResultDuration=i.since; p.reuseUnlockResultMode=i.mode; ReuseUnlockInfo x{}; TRY(e->CheckReuseUnlockResult(p,x)); o.type=x.authType; put(o.token,x.token); put(o.s,x.enrolledState); return 0; }
  case 24:{ IN(Udid); return code(e->PrepareRemoteAuth(get(i))); }
  case 25:{ IN(RemoteIn); OUT(Schedule); ScheduleInfo s{}; TRY(e->GetLocalScheduleFromMessage(get(i.peer),get(i.text),s)); put(o,s); return 0; }
  case 26:{ IN(SignedIn); OUT(Bytes); vector<uint8_t> v; TRY(e->GetSignedExecutorInfo(get(i.types),i.role,get(i.peer),v)); put(o,v); return 0; }
  case 27:{ IN(RemoteIn); OUT(Result); AuthResultInfo x{}; TRY(e->GetAuthResultFromMessage(get(i.peer),get(i.text),x)); put(o,x,0); return 0; }
  case 28:{ IN(ConfigIn); if(i.type!=PIN_EXPIRED_PERIOD&&i.type!=ENABLE_STATUS)return NOT_SUPPORTED; GlobalConfigParam p{}; p.type=i.type; if(i.type==ENABLE_STATUS)p.value.enableStatus=i.on; else p.value.pinExpiredPeriod=i.period; p.userIds=get(i.users); p.authTypes=get(i.types); return code(e->SetGlobalConfigParam(p)); }
  case 29:{ IN(uint64_t); OUT(Credential); CredentialInfo c{}; TRY(e->GetCredentialById(i,c)); put(o,c); return 0; }
  case 30:{ IN(TokenIn); OUT(TokenOut); UserAuthTokenPlain p{}; vector<uint8_t> s; TRY(e->VerifyAuthToken(get(i.token),i.since,p,s)); o.version=p.version; o.user=p.userId; raw(o.challenge,p.challenge); o.time=p.timeInterval; o.trust=p.authTrustLevel; o.type=p.authType; o.mode=p.authMode; o.level=p.securityLevel; o.kind=p.tokenType; o.secure=p.secureUid; o.enrolled=p.enrolledId; o.credential=p.credentialId; put(o.collector,p.collectorUdid); put(o.verifier,p.verifierUdid); put(o.secret,s); return 0; }
  case 31:{ IN(ResultIn); OUT(Credentials); vector<CredentialInfo> v; TRY(e->UpdateAbandonResult(i.user,get(i.text),v)); put(o,v); return 0; }
  case 32:{ typedef List<int32_t,32> Users; IN(Users); OUT(Credentials); vector<CredentialInfo> v; TRY(e->ClearUnavailableCredential(get(i),v)); put(o,v); return 0; }
  case 33:{ OUT(Credentials); return 0; } // profiles below a user: OpenHarmony's engine keeps nothing for them either
  default: return NOT_SUPPORTED; } }
}
// 0: the call has arrived, the answer is in the third block
extern "C" __attribute__((visibility("default"))) int user_auth_tee(uint32_t command,const void*in,uint32_t nin,void*out,uint32_t nout,void*common,uint32_t ncommon){ if(!common||ncommon!=sizeof(Common))return -1; auto&c=*(Common*)common; memset(&c,0,sizeof c); std::lock_guard<std::mutex> g(lock); try{ c.result=run(command,in,nin,out,nout); }catch(const Bad&){ c.result=BAD_PARAMETERS; if(out)memset(out,0,nout); } return 0; }
