#include "keyword.h"
#include <limits.h>
#include <math.h>
#include <string.h>

// The coefficient tables are initialized once by the single audio consumer.
// Three Goertzel bins per band give a compact short-time spectral envelope.
static void features(const int16_t *pcm, int8_t *bands)
{
    static const float hz[KW_BANDS+1]={160,280,400,540,710,920,1190,1510,1870,2300,2860,3610,4700};
    static float coefficients[KW_BANDS][3], window[KW_BLOCK];
    if (!window[1]) {
        for (int i=0;i<KW_BLOCK;i++)
            window[i]=0.5f-0.5f*cosf(6.2831853f*i/(KW_BLOCK-1));
        for (int j=0;j<KW_BANDS;j++) for (int k=0;k<3;k++) {
            float freq=hz[j]+(hz[j+1]-hz[j])*(k+0.5f)/3;
            coefficients[j][k]=2*cosf(6.2831853f*freq/16000);
        }
    }
    float x[KW_BLOCK], level[KW_BANDS], top=0;
    for (int i=0;i<KW_BLOCK;i++) x[i]=window[i]*pcm[i];
    for (int j=0;j<KW_BANDS;j++) {
        float energy=1;
        for (int k=0;k<3;k++) {
            float c=coefficients[j][k], u=0,v=0;
            for (int i=0;i<KW_BLOCK;i++) {
                float next=x[i]+c*u-v;
                v=u;
                u=next;
            }
            energy+=u*u+v*v-c*u*v;
        }
        level[j]=3.0103f*log2f(fmaxf(energy,1));
        if (level[j]>top) top=level[j];
    }
    for (int j=0;j<KW_BANDS;j++)
        bands[j]=(int8_t)fmaxf(-40,level[j]-top);
}

static void compress(const kw_stream_t *s, kw_pattern_t *out)
{
    int n=(int)(s->used-s->trailing);
    out->frames=n;
    for (int t=0;t<KW_STEPS;t++) {
        int mid=(2*t+1)*n/(2*KW_STEPS);
        int start=mid>0 ? mid-1 : mid;
        int end=mid+2<n ? mid+2 : n;
        for (int b=0;b<KW_BANDS;b++) {
            int sum=0;
            for (int j=start;j<end;j++) sum+=s->bands[j][b];
            out->contour[t][b]=sum/(end-start);
        }
    }
}

bool kw_feed(kw_stream_t *s, const int16_t *pcm, kw_pattern_t *out)
{
    if (s->refractory) { --s->refractory; return false; }
    int total=0;
    for (int i=0;i<KW_BLOCK;i++) total+=pcm[i];
    int avg=total/KW_BLOCK;
    unsigned magnitude=0, roughness=0;
    for (int i=0;i<KW_BLOCK;i++) {
        int diff=pcm[i]-avg;
        if (i) {
            int delta=pcm[i]-pcm[i-1];
            roughness+=(unsigned)(delta<0 ? -delta : delta);
        }
        magnitude+=(unsigned)(diff<0 ? -diff : diff);
    }
    float energy=(float)magnitude/KW_BLOCK;
    float threshold=fmaxf(130,3.2f*s->floor);
    // Estimate sample-to-sample variation without a second transform.
    // Stationary hiss can exceed the energy threshold even in a pause.
    // For uncorrelated noise the ratio approaches sqrt(2). Let these
    // windows update the noise floor instead of extending an utterance.
    bool correlated=10U*roughness < 12U*magnitude;
    bool active=correlated && energy>(s->used ? threshold*0.68f : threshold);
    if (!s->used && !active) {
        s->floor+=0.08f*(energy-s->floor);
        return false;
    }
    if (active) {
        ++s->voiced;
        s->trailing=0;
    } else ++s->trailing;
    if (active) features(pcm,s->bands[s->used]);
    else memset(s->bands[s->used],-40,KW_BANDS);
    ++s->used;
    if (s->used<KW_LIMIT && s->trailing<16) return false;
    bool complete=s->trailing>=16 && s->voiced>=12 && s->used-s->trailing>=17;
    if (complete) {
        // Remove the pause between words before comparing phrase contours.
        unsigned kept=0;
        for (unsigned i=0;i<s->used-s->trailing;i++) {
            bool silent=true;
            for (int j=0;j<KW_BANDS;j++) if (s->bands[i][j]!=-40) silent=false;
            if (silent) continue;
            if (kept!=i) memcpy(s->bands[kept],s->bands[i],KW_BANDS);
            ++kept;
        }
        s->used=kept+s->trailing;
        if (kept<17) complete=false;
        else compress(s,out);
    }
    // A long continuous sound cannot be chopped into a series of triggers.
    if (!s->trailing) s->floor+=0.2f*(energy-s->floor);
    s->used=s->voiced=s->trailing=0;
    return complete;
}

// Keep saved contours compatible. Ignore weak bins at comparison time
// because small changes in the ambient floor can dominate their dB error.
static int audible(int level) { return level < -20 ? -20 : level; }

bool kw_valid(const kw_pattern_t *p)
{
    if (p->frames<17 || p->frames>KW_LIMIT-16) return false;
    int change=0;
    for (int t=0;t<KW_STEPS;t++) for (int b=0;b<KW_BANDS;b++) {
        int v=p->contour[t][b];
        if (v>0 || v < -40) return false;
        int d=audible(v)-audible(p->contour[0][b]);
        change+=d*d;
    }
    return change>KW_STEPS*KW_BANDS*4;
}

static int lower(int a,int b) { return a<b ? a : b; }

int kw_distance(const kw_pattern_t *a, const kw_pattern_t *b)
{
    if (!kw_valid(a) || !kw_valid(b) ||
        10*a->frames>16*b->frames || 10*b->frames>16*a->frames) return 10000;
    // Banded dynamic time warping. Penalize insertions to avoid matching
    // short fragments and constrain local timing to three template steps.
    int rows[2][KW_STEPS+1];
    for (int i=0;i<=KW_STEPS;i++) rows[0][i]=i ? INT_MAX/4 : 0;
    for (int i=1;i<=KW_STEPS;i++) {
        int *prev=rows[(i-1)%2], *row=rows[i%2];
        row[0]=INT_MAX/4;
        for (int j=1;j<=KW_STEPS;j++) {
            if (i-j>3 || j-i>3) { row[j]=INT_MAX/4; continue; }
            int cost=0;
            for (int k=0;k<KW_BANDS;k++) {
                int d=audible(a->contour[i-1][k])-audible(b->contour[j-1][k]);
                cost+=d*d;
            }
            row[j]=cost+lower(prev[j-1],lower(prev[j],row[j-1])+KW_BANDS*6);
        }
    }
    // Quarter units retain precision after halving the compared dB range.
    return 4*rows[KW_STEPS%2][KW_STEPS]/(KW_STEPS*KW_BANDS);
}

bool kw_matches(const kw_pair_t *pair, const kw_pattern_t *pattern)
{
    int a=kw_distance(&pair->example[0],pattern);
    int b=kw_distance(&pair->example[1],pattern);
    // A repeatable pair gets a narrow tolerance. Bound the acceptance
    // radius for less consistent speakers and require both references.
    int spread=kw_distance(&pair->example[0],&pair->example[1]);
    // With weak bins suppressed, near-homophones can have similar costs.
    // Keep a tight best-example bound even for a varied enrollment pair.
    int radius=lower(17,3+spread/5);
    return spread<=70 && lower(a,b)<=radius && a+b<=2*radius+spread;
}
