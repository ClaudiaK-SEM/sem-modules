// for Linux
#include <cstdio>
#include <codecvt>
#include <locale>
#include <string>


#include "../se_sdk3/mp_sdk_audio.h"
#define _USE_MATH_DEFINES
#include <math.h>
#include <cmath>
#include <cstdint>

#define NCoef 8

#include <mutex>
/*
WaveTable generator based of *.kxw  files from Claudia Kalensky ^^.

Permission has been granted to release this port under the MIT license:

This software is provided 'as-is', without any express or implied
warranty.  In no event will the authors be held liable for any damages
arising from the use of this software.

Permission is granted to anyone to use this software for any purpose,
including commercial applications, and to alter it and redistribute it
freely, subject to the following restrictions:

1. The origin of this software must not be misrepresented; you must not
claim that you wrote the original software. If you use this software
in a product, an acknowledgment in the product documentation would be
appreciated but is not required.
2. Altered source versions must be plainly marked as such, and must not be
misrepresented as being the original software.
3. This notice may not be removed or altered from any source distribution.

CK code adapted on SDk3 base of original Jeff's code.
http://www.synthedit.com/files/se_sdk.zip.

Claudia Kalensky (KX77FREE) since  09 2024 modifications list:
- Added Voltage to Hertz and Sine tables.
- Added PW and Phase Modulation, same amount of SE oscillatorHD.
- Added static mode process.
- Added four gate modes: Free, Gate, GateVoice, Voice.
- Added C.Kalensky's oversampling IIR filters (built with Winfilter), all oscillator cycles are oversampled up x16.
- Added Internal Sync and External Sync processes.

To use Internal Sync you must connect and use SyncPitch input with same values of the pitch of master oscillator.

Solved:
2026/12 done ->(So waiting I find something good I set the reset phase to 0 but that increases the aliasing noise vs the Internal Sync.)

Internal Sync quality with x4 oversampling (96k*4=384k) is similar or better of SE oscillator in oversampled x8 container
(48k*8=384k, SE uses always a multiple of 44.1k or 48k when you set its oversampling factor).
Internal Sync uses less CPU use because only the wave cycle are oversampled and only one down filter is used.
I limited the oversampling factor to 16 and when the samplerate is equal or upper than 176.4k, this one is divised by two
to optimize the plugin CPU use ^^.

- Added low pass filter to smooth or more the waveforms.
- Added pitch voltage limit choice: 10, 10.3, 10.5.
- Added Pink and White noise processes from Jeff's HD oscillator, no changes.
- Fully tested on SE PolyMod KX and SE Modular ME vst3 plugins.

The modified sources are available on :
https://kx77free.pages-perso.free.fr/data/Some-KX77FREE-sem-source-code.zip

The releases are done with Code::Blocks and MSV 2022, Stable SDK, this module is included inside the
X64 CK KX77FREE Tools.sem


2026/12
- Improvement of external sync
- Added CK WaveTable oscillator code, WT processes, (©2007 Claudia Kalensky - KX77FREE) to read the *.kxw files (KX77FREE WaveTracer files)of the base of Polyblep Oscillator
- Added HP filter set at -2.5 volts to kill DC offset to oscillator using Sync with on off.
- Added LP filter (9.5 or 10.5 volts) to kill the little gibbs on the shapes.
- DC constant on Pulse waveform to avoid audio peaks at 0dBFs
- Added no oversampled processes when sync is not used
- Added a possibility to custom the PWM (Pulse) by changing the waveform originally based on SAW, possibility also to mix 2 waveforms (W2 with W3)
*/
using namespace gmpi;

FILE* openBinaryUnicode(const std::wstring& path)
{
#ifdef _WIN32
    return _wfsopen(path.c_str(), L"rb",_SH_DENYNO);
#else
    std::wstring_convert<std::codecvt_utf8<wchar_t>> toUtf8;
    const std::string utf8Path = toUtf8.to_bytes(path);
    return std::fopen(utf8Path.c_str(), "rb");
#endif
}

const double size_end=2048;
const int table_size_RD=2048;
const int ntbl_RD=60;

const double knbh_RD=(1.0/(12.0/(120.0/ntbl_RD)));
const double knbh_RD10=10.0-knbh_RD;
const int ikwH=(4360+int(knbh_RD10/knbh_RD)*table_size_RD);

const double TWO_PI = 2 * M_PI;

/*template<typename T>
inline double bitwise2( T &t)
{
    //test of relative CPU use oversampling x16 internal sync, Ramp 96k, OscWT tests
    //if (t >= 1.0)t -= 1.0;
    //if (t >= 1.0)t -= int(t);//1.74
    //t -= static_cast<int64_t>(t);//1.73
    //if (t >= 1.0)t -= static_cast<int32_t>(t);//1.74
    if (t >= 1.0)t -= static_cast<int64_t>(t);//1.71-> I keep this one
    return t;
}*/

inline double bitwise2(double t)
{
    if (t >= 1.0)t -= static_cast<int64_t>(t);//1.70
    return t;
}

//Prevent negative phase mod
inline double warp2(double t)
{
    if (t >= 1.0)t -= 1.0;
    if (t <= 0.0)t += 1.0;
    return t;
}

/*inline double warp1(double t)
{
    t=t >= 1.0 ? t - 1.0 : t;
    t=t <= 0.0 ? t + 1.0 : t;
    return t;
}*/

/*inline double warp3(double t)
{
    t -= static_cast<double>(t >= 1.0);
    t += static_cast<double>(t <= 0.0);
    return t;
}*/


/*template<typename T>
inline int64_t bitwiseOrZero(const T &t)
{
	return static_cast<int64_t>(t) | 0;
}*/

    const float ACoef2[NCoef+1] = {
        0.00043129342223095427,
        0.00345034737784763410,
        0.01207621582246671900,
        0.02415243164493343800,
        0.03019053955616679900,
        0.02415243164493343800,
        0.01207621582246671900,
        0.00345034737784763410,
        0.00043129342223095427
    };

    const float BCoef2[NCoef+1] = {
        1.00000000000000000000,
        -3.81307666472334230000,
        8.19217369565690840000,
        -11.75732332758495600000,
        12.11412703451017900000,
        -9.07397777071923710000,
        4.82474299365420210000,
        -1.67857586087027230000,
        0.30113216341142074000
    };

    const double ACoef4[NCoef+1] = {
        0.00000181304578931014,
        0.00001450436631448116,
        0.00005076528210068406,
        0.00010153056420136812,
        0.00012691320525171014,
        0.00010153056420136812,
        0.00005076528210068406,
        0.00001450436631448116,
        0.00000181304578931014
    };

    const double BCoef4[NCoef+1] = {
        1.00000000000000000000,
        -6.59235207600965630000,
        19.73558619351161500000,
        -34.94728712084968000000,
        39.96587148192154600000,
        -30.19400773738576400000,
        14.70933961900473900000,
        -4.22467872016003910000,
        0.54798974073199846000
    };

    const double ACoef8[NCoef+1] = {
        0.00000001061136450579,
        0.00000008489091604633,
        0.00000029711820616217,
        0.00000059423641232434,
        0.00000074279551540542,
        0.00000059423641232434,
        0.00000029711820616217,
        0.00000008489091604633,
        0.00000001061136450579
    };

    const double BCoef8[NCoef+1] = {
        1.00000000000000000000,
        -7.41819944497597120000,
        24.28170337313563500000,
        -45.79603224918552900000,
        54.42326557826229600000,
        -41.72424550978183800000,
        20.15088518220861100000,
        -5.60469722125069050000,
        0.68732292155578545000
    };


class OscWT : public MpBase2
{
	AudioInPin pinPitch;
	AudioInPin pinPulseWidth;
	AudioInPin pinPhaseMod;
	AudioInPin pinSyncIn;
	AudioInPin pinSyncPitch;
	IntInPin pinWaveform;
	IntInPin pinSyncMode;
	IntInPin pinOverFactor;
	BoolInPin pinBypass;
	IntInPin pinResetMode;
	AudioOutPin pinAudioOut;
	FloatInPin pinVoiceActive;
    IntInPin pinVoltLimit;
	IntInPin pinHP;
	StringInPin pinDatasPath;
	IntInPin pinType;
	IntInPin pinWnbr;
	IntInPin pinType2;
	IntInPin pinWnbr2;
	IntInPin pinType3;
	IntInPin pinWnbr3;
	IntInPin pinHpWT2;
	AudioInPin pinPwLevel;
	IntInPin pinW2W3;
	IntInPin pinEco;
	//IntInPin pinQuality;



    double kw;
	//int quality_RD;
	//double knbh_RD;

	//int table_size_RD=2048;
	//double size_end=2048.0;
	//int ntbl_RD=60;

    float *wav_tbl = {};
    float *wav_tbl2 = {};
    float *wav_tbl3 = {};

    double test=0.0000001;
    double test2=0.0000001;
    double test3=0.0000001;

    int init=0;

    int m_type=-1;
    int m_wnbr=-1;
    int m_type2=-1;
    int m_wnbr2=-1;
    int m_type3=-1;
    int m_wnbr3=-1;

 	double vh;
//    int ikwH;
    int vh_ikwH;
//    double knbh_RD10;

    int zeroSamplesCounter = 0;//need for sleep process like OscillatorHD

    //int init=1;

    // to be sure that the if() pin tests  works !!
    int m_Eco=-1;// -1 doesn't exist in the enum lists
    int m_W2W3=-1;
    int m_Waveform=-1;
    int m_SyncMode=-1;
    int m_OverFactor=-1;
    bool m_Bypass=true;
    int m_ResetMode=-1;
    int m_VoltLimit=-1;

	double FreqInc;
	double FreqIncSync;

	//double Ft = 0.0; // The current phase [0.0..1.0) of the PolyBlepOscWT.
	double t = 0.0; // The current phase [0.0..1.0) of the PolyBlepOscWT.
	double Mt = 0.0; // The current phase [0.0..1.0) of the PolyBlepOscWT.

    float prev_tuning=-100.f;
    float prev_tuning2=-100.f;
    //float mcut=-100.f;

    //for testing sync pitch
    //int countF=0;
    //double Mfreq;
    //double OverSpl;

	unsigned int random;
	// pink noise stuff
	float buf0=0.0f;
	float buf1=0.0f;
	float buf2=0.0f;
	float buf3=0.0f;
	float buf4=0.0f;
	float buf5=0.0f;


    int loopI;
    int loopJ;
    int OverFactor;
    double sampleRate;
    //double OneHertz;

    double volt_tbl[20608];
    //double sine_tbl[10508];
    //float p6_tbl[10508];

    //double saw_tbl[10008];

 	//for shared look up tables
 	//double* volt_tbl = {};
	//double* sine_tbl = {};
	//float* p6_tbl = {};

    double Lfp6;
    double fp6;
    double yp6;
    double fp6b;
    double yp6b;
    double hp;
    double hpPw;
    double PwDc;
    double SLp;
    double yS;
    double yS2;

    double delay_inI;
    double delay_inJ;
    double msync;
    float VoltLimit=10.33333333333f;

    double AyD8[NCoef+1]; //output samples
    double AxD8[NCoef+1]; //input samples
    double AyD4[NCoef+1]; //output samples
    double AxD4[NCoef+1];
    double AyD2[NCoef+1]; //output samples
    double AxD2[NCoef+1];

    double ByD8[NCoef+1]; //output samples
    double BxD8[NCoef+1]; //input samples
    double ByD4[NCoef+1]; //output samples
    double BxD4[NCoef+1];
    double ByD2[NCoef+1]; //output samples
    double BxD2[NCoef+1];

    double overA[16];
    double overB[16];

    double AyU8[NCoef+1]; //output samples
    double AxU8[NCoef+1]; //input samples
    double AyU4[NCoef+1]; //output samples
    double AxU4[NCoef+1];
    double AyU2[NCoef+1]; //output samples
    double AxU2[NCoef+1];

    double ByU8[NCoef+1]; //output samples
    double BxU8[NCoef+1]; //input samples
    double ByU4[NCoef+1]; //output samples
    double BxU4[NCoef+1];
    double ByU2[NCoef+1]; //output samples
    double BxU2[NCoef+1];

    double UoverA[16];
    double UoverB[16];



public:
	OscWT()
	{
		initializePin( pinPitch );
		initializePin( pinPulseWidth );
        initializePin( pinPhaseMod );
		initializePin( pinSyncIn );
		initializePin( pinSyncPitch );
        initializePin( pinWaveform );
		initializePin( pinSyncMode );
		initializePin( pinOverFactor );
		initializePin( pinBypass );
		initializePin( pinResetMode );
		initializePin( pinAudioOut );
		initializePin( pinVoiceActive );
		initializePin( pinVoltLimit );
        initializePin( pinHP );
        initializePin( pinDatasPath );
        initializePin( pinType );
        initializePin( pinWnbr );
        initializePin( pinType2 );
        initializePin( pinWnbr2 );
        initializePin( pinType3 );
        initializePin( pinWnbr3 );
        initializePin( pinHpWT2 );
        initializePin( pinPwLevel );
        initializePin( pinW2W3 );
        initializePin( pinEco );
        //initializePin( pinQuality );
	}

	int32_t MP_STDCALL open() override
	{

        static std::mutex safeInit;
        std::lock_guard<std::mutex> lock(safeInit);

        int32_t handle;
        getHost()->getHandle(handle);

        wchar_t wav_name[50];
        swprintf(wav_name,sizeof(wav_name)/sizeof(wchar_t), L"CK77wt_WAV %x", handle);

        int32_t need_initialise_wav = 0;
        getHost()->allocateSharedMemory( wav_name, (void**) &wav_tbl, -1, 127256*sizeof(float), need_initialise_wav );

        wchar_t wav_name2[50];
        swprintf(wav_name2,sizeof(wav_name2)/sizeof(wchar_t), L"CK77wt_WAV2 %x", handle);

        int32_t need_initialise_wav2 = 0;
        getHost()->allocateSharedMemory( wav_name2, (void**) &wav_tbl2, -1, 127256*sizeof(float), need_initialise_wav2 );

        wchar_t wav_name3[50];
        swprintf(wav_name3,sizeof(wav_name3)/sizeof(wchar_t), L"CK77wt_WAV3 %x", handle);

        int32_t need_initialise_wav3 = 0;
        getHost()->allocateSharedMemory( wav_name3, (void**) &wav_tbl3, -1, 127256*sizeof(float), need_initialise_wav3 );


        /*
        //getSampleRate() test not robust on this module-> Must checked more !!!

        int32_t needInitialize = 0;
        getHost()->allocateSharedMemory( L"CK_osc_volt", (void**)&volt_tbl, getSampleRate(), 20608*sizeof(double), needInitialize );

        //int32_t needInitialize1 = 0;
        //getHost()->allocateSharedMemory( L"CK_osc_sine", (void**)&sine_tbl, getSampleRate(), 10508*sizeof(double), needInitialize1 );

        //int32_t needInitialize2 = 0;
        //getHost()->allocateSharedMemory( L"CK_LP6_coef", (void**)&p6_tbl, getSampleRate(), 10508*sizeof(float), needInitialize2 );


        if(needInitialize) //last initialize test !!
        {

            sampleRate=getSampleRate();

            //because I did my LP setting at 96k, it's my usual sampleRate, the one pole coef was done with 44.1k
            //to delete the oversampling peaks on the shape...
            double coef=sampleRate/48000;
            double ref_v=7.75+coef;


            double f=440.0*pow(2.0,(10.5-5.0));
            double maxf=f/sampleRate;
            fp6 = exp(-TWO_PI * maxf);


            double f2=440.0*pow(2.0,(-2.5-5.0));
            double maxf2=f2/sampleRate;
            fp6b = exp(-TWO_PI * maxf2);


            double f3=440.0*pow(2.0,(ref_v-5.0));
            double maxf3=f3/sampleRate;
            Lfp6 = exp(-TWO_PI * maxf3);


            double OneHertz =1.0 /sampleRate; //f = 1 hertz

            for(int i=-10000;i<10600;i++)//10.5 volts = 10500 + 100 secure spl
            {
            double volt=double(i)*0.001f;
            volt_tbl[i+10000]=(440.0*pow(2.0,volt-5.0)*OneHertz);
            }

            //for(int i=0;i<10501;i++)// no pb for sine_tbl to calculate up to 1.05
            //{
            //float volt=float(i*0.001);
            //float f=440.0f*powf(2.0f,(volt-5.0f));
            //float maxf=f/sampleRate;
            //p6_tbl[i] = expf(-TWO_PI * maxf);
            ////double x=double(i*0.0001);
            ////sine_tbl[i]=sin(TWO_PI * x);
            ////saw_tbl[i]=x;
            //}
        }*/


        zeroSamplesCounter = 0;//need for sleep process like OscillatorHD

        // to be sure that the if() pin tests  works !!
        m_Eco=-1;// -1 doesn't exist in the enum lists
        m_W2W3=-1;
        m_Waveform=-1;
        m_SyncMode=-1;
        m_OverFactor=-1;
        m_Bypass=true;
        m_ResetMode=-1;
        m_VoltLimit=-1;

        msync=0.0;
        t = 0.0; // The current phase [0.0..1.0) of the PolyBlepOscWT.
        Mt = 0.0; // The current phase [0.0..1.0) of the PolyBlepOscWT.

        prev_tuning=-100.f;
        prev_tuning2=-100.f;
        //mcut=-100.f;

        buf0=0.0f;
        buf1=0.0f;
        buf2=0.0f;
        buf3=0.0f;
        buf4=0.0f;
        buf5=0.0f;

        test=0.0000001;
        test2=0.0000001;
        test3=0.0000001;
        init=0;
        m_type=-1;
        m_wnbr=-1;
        m_type2=-1;
        m_wnbr2=-1;
        m_type3=-1;
        m_wnbr3=-1;

//        table_size_RD=2048;
//        size_end=2048.0;
//        ntbl_RD=60;
//        knbh_RD=(1.0/(12.0/(120.0/ntbl_RD)));
//        knbh_RD10=10.0-knbh_RD;
//        ikwH=(4360+int(knbh_RD10/knbh_RD)*table_size_RD);

		Volt();

		ResetF();

		return MpBase2::open();
	}

    void Volt()
    {

        sampleRate=getSampleRate();

        double OneHertz =1.0 /sampleRate; //f = 1 hertz


        //because I did my LP setting at 96k, it's my usual sampleRate, the one pole coef was done with 44.1k
        //to delete the oversampling peaks on the shape...
        double coef=sampleRate/48000;
        double ref_v=7.75+coef;

        double f=440.0*pow(2.0,(10.5-5.0));
        double maxf=f/sampleRate;
        fp6 = exp(-TWO_PI * maxf);

        double f2=440.0*pow(2.0,(-2.5-5.0));
        double maxf2=f2/sampleRate;
        fp6b = exp(-TWO_PI * maxf2);

        double f3=440.0*pow(2.0,(ref_v-5.0));
        double maxf3=f3/sampleRate;
        Lfp6 = exp(-TWO_PI * maxf3);

        double f4=440.0*pow(2.0,0);
        double maxf4=f4/sampleRate;
        SLp = exp(-TWO_PI * maxf4);

        for(int i=-10000;i<10600;i++)//10.5 volts = 10500 + 100 secure spl
        {
        double volt=double(i)*0.001f;
        volt_tbl[i+10000]=(440.0*pow(2.0,volt-5.0)*OneHertz);
        }

        //for(int i=0;i<10501;i++)// no pb for sine_tbl to calculate up to 1.05
        //{
        //float volt=float(i*0.001);
        //float f=440.0f*powf(2.0f,(volt-5.0f));
        //float maxf=f/sampleRate;
        //p6_tbl[i] = expf(-TWO_PI * maxf);
        ////double x=double(i*0.0001);
        ////sine_tbl[i]=sin(TWO_PI * x);
        ////saw_tbl[i]=x;
        //}
    }

    void ResetF()
    {

        msync=0;
        delay_inI=0;
        delay_inJ=0;
        yp6=0.0;
        yp6b=0.0;
        yS=0.0;
        yS2=0.0;

        int n;
        //shift the old samples
        for(n=NCoef; n>0; n--)
        {
        AxD2[n] = 0.;
        AyD2[n] = 0.;
        AxD4[n] = 0.;
        AyD4[n] = 0.;
        AxD8[n] = 0.;
        AyD8[n] = 0.;
        BxD2[n] = 0.;
        ByD2[n] = 0.;
        BxD4[n] = 0.;
        ByD4[n] = 0.;
        BxD8[n] = 0.;
        ByD8[n] = 0.;

        AxU2[n] = 0.;
        AyU2[n] = 0.;
        AxU4[n] = 0.;
        AyU4[n] = 0.;
        AxU8[n] = 0.;
        AyU8[n] = 0.;
        BxU2[n] = 0.;
        ByU2[n] = 0.;
        BxU4[n] = 0.;
        ByU4[n] = 0.;
        BxU8[n] = 0.;
        ByU8[n] = 0.;

       }
    }

void WaveTable()
{
size_t DataSize=0;
test=0.000001;


    if(!pinDatasPath.getValue().empty())// if not empty
    {
        //Relative path, Host resolves the filename
        std::wstring filename = pinDatasPath.getValue();
        wchar_t fullFilename[1024];
        getHost()->resolveFilename(filename.c_str(), sizeof(fullFilename) / sizeof(fullFilename[0]), fullFilename);

        std::wstring pathR = fullFilename;// unicode

        //Absolute path option
        //std::wstring pathR = pinDatasPath;// unicode

        //std::string pathR=path_data;



        if((pathR[pathR.length()-1]==L'w' || pathR[pathR.length()-1]==L'W') && (pathR[pathR.length()-2]==L'x' || pathR[pathR.length()-2]==L'X') && (pathR[pathR.length()-3]==L'k' || pathR[pathR.length()-3]==L'K')&& pathR[pathR.length()-4]==L'.')
        {

                        int size_pathR=pathR.length()-9;
                        pathR.erase(size_pathR,9);

                        wchar_t file_name[50];

                        int twnbr=pinWnbr;

                        //Med quality WaveTable is the default setting, 60 wavetables of 2048 spl
                        if(pinType==0)swprintf(file_name, sizeof(file_name)/sizeof(wchar_t), L"/osc-sine-%i.kxw", twnbr);
                        if(pinType==1)swprintf(file_name, sizeof(file_name)/sizeof(wchar_t), L"/osc-tri-%i.kxw", twnbr);
                        if(pinType==2)swprintf(file_name, sizeof(file_name)/sizeof(wchar_t), L"/osc-saw-%i.kxw", twnbr);
                        if(pinType==3)swprintf(file_name, sizeof(file_name)/sizeof(wchar_t), L"/osc-sqr-%i.kxw", twnbr);
                        if(pinType==4)swprintf(file_name, sizeof(file_name)/sizeof(wchar_t), L"/osc-free-%i.kxw", twnbr);


                        pathR.insert(size_pathR,file_name);

                        /*errno_t err;
                        FILE* extradataW;
                        err = _wfopen_s(&extradataW,pathR.c_str(),L"rb");

                        //if(err==0)*/


                        //FILE* extradataW = _wfsopen(pathR.c_str(),L"rb",_SH_DENYNO);
                        //FILE* extradataW = _wfopen(pathR.c_str(),L"rb");

                        FILE* extradataW = openBinaryUnicode(pathR);
                        if(extradataW)
                        {
                        int s=(table_size_RD*ntbl_RD)+256+4096+8;
                        DataSize=fread( wav_tbl, sizeof( float ) , s , extradataW );
                        fclose(extradataW);
                        if(DataSize==s)test=1.0;
                        }




         }

    }

}
void WaveTable2()
{
size_t DataSize=0;
test2=0.000001;


    if(!pinDatasPath.getValue().empty())// if not empty
    {
        //Relative path, Host resolves the filename
        std::wstring filename = pinDatasPath.getValue();
        wchar_t fullFilename[1024];
        getHost()->resolveFilename(filename.c_str(), sizeof(fullFilename) / sizeof(fullFilename[0]), fullFilename);

        std::wstring pathR = fullFilename;// unicode

        //Absolute path option
        //std::wstring pathR = pinDatasPath;// unicode

        //std::string pathR=path_data;



        if((pathR[pathR.length()-1]==L'w' || pathR[pathR.length()-1]==L'W') && (pathR[pathR.length()-2]==L'x' || pathR[pathR.length()-2]==L'X') && (pathR[pathR.length()-3]==L'k' || pathR[pathR.length()-3]==L'K')&& pathR[pathR.length()-4]==L'.')
        {

                        int size_pathR=pathR.length()-9;
                        pathR.erase(size_pathR,9);

                        wchar_t file_name[50];

                        int twnbr2=pinWnbr2;

                        //Med quality WaveTable is the default setting, 60 wavetables of 2048 spl
                        if(pinType2==0)swprintf(file_name, sizeof(file_name)/sizeof(wchar_t), L"/osc-sine-%i.kxw", twnbr2);
                        if(pinType2==1)swprintf(file_name, sizeof(file_name)/sizeof(wchar_t), L"/osc-tri-%i.kxw", twnbr2);
                        if(pinType2==2)swprintf(file_name, sizeof(file_name)/sizeof(wchar_t), L"/osc-saw-%i.kxw", twnbr2);
                        if(pinType2==3)swprintf(file_name, sizeof(file_name)/sizeof(wchar_t), L"/osc-sqr-%i.kxw", twnbr2);
                        if(pinType2==4)swprintf(file_name, sizeof(file_name)/sizeof(wchar_t), L"/osc-free-%i.kxw", twnbr2);


                        pathR.insert(size_pathR,file_name);

                        /*errno_t err;
                        FILE* extradataW;
                        err = _wfopen_s(&extradataW2,pathR.c_str(),L"rb");

                        //if(err==0)*/
                        //FILE* extradataW2 = _wfsopen(pathR.c_str(),L"rb",_SH_DENYNO);
                        //FILE* extradataW = _wfopen(pathR.c_str(),L"rb");
                        FILE* extradataW2 = openBinaryUnicode(pathR);
                        if(extradataW2)
                        {
                        int s=(table_size_RD*ntbl_RD)+256+4096+8;
                        DataSize=fread( wav_tbl2, sizeof( float ) , s , extradataW2 );
                        fclose(extradataW2);
                        if(DataSize==s)test2=1.0;
                        }

         }

    }

}
void WaveTable3()
{
size_t DataSize=0;
test3=0.000001;


    if(!pinDatasPath.getValue().empty())// if not empty
    {
        //Relative path, Host resolves the filename
        std::wstring filename = pinDatasPath.getValue();
        wchar_t fullFilename[1024];
        getHost()->resolveFilename(filename.c_str(), sizeof(fullFilename) / sizeof(fullFilename[0]), fullFilename);

        std::wstring pathR = fullFilename;// unicode

        //Absolute path option
        //std::wstring pathR = pinDatasPath;// unicode

        //std::string pathR=path_data;



        if((pathR[pathR.length()-1]==L'w' || pathR[pathR.length()-1]==L'W') && (pathR[pathR.length()-2]==L'x' || pathR[pathR.length()-2]==L'X') && (pathR[pathR.length()-3]==L'k' || pathR[pathR.length()-3]==L'K')&& pathR[pathR.length()-4]==L'.')
        {

                        int size_pathR=pathR.length()-9;
                        pathR.erase(size_pathR,9);

                        wchar_t file_name[50];

                        int twnbr3=pinWnbr3;

                        //Med quality WaveTable is the default setting, 60 wavetables of 2048 spl
                        if(pinType3==0)swprintf(file_name, sizeof(file_name)/sizeof(wchar_t), L"/osc-sine-%i.kxw", twnbr3);
                        if(pinType3==1)swprintf(file_name, sizeof(file_name)/sizeof(wchar_t), L"/osc-tri-%i.kxw", twnbr3);
                        if(pinType3==2)swprintf(file_name, sizeof(file_name)/sizeof(wchar_t), L"/osc-saw-%i.kxw", twnbr3);
                        if(pinType3==3)swprintf(file_name, sizeof(file_name)/sizeof(wchar_t), L"/osc-sqr-%i.kxw", twnbr3);
                        if(pinType3==4)swprintf(file_name, sizeof(file_name)/sizeof(wchar_t), L"/osc-free-%i.kxw", twnbr3);


                        pathR.insert(size_pathR,file_name);

                        /*errno_t err;
                        FILE* extradataW3;
                        err = _wfopen_s(&extradataW3,pathR.c_str(),L"rb");

                        //if(err==0)*/
                        //FILE* extradataW3 = _wfsopen(pathR.c_str(),L"rb",_SH_DENYNO);
                        //FILE* extradataW3 = _wfopen(pathR.c_str(),L"rb");
                        FILE* extradataW3 = openBinaryUnicode(pathR);
                        if(extradataW3)
                        {
                        int s=(table_size_RD*ntbl_RD)+256+4096+8;
                        DataSize=fread( wav_tbl3, sizeof( float ) , s , extradataW3 );
                        fclose(extradataW3);
                        if(DataSize==s)test3=1.0;
                        }

         }

    }

}
void subProcessSineNoSync(int sampleFrames)
{
		auto pitch = getBuffer(pinPitch);
		auto pulseWidth = getBuffer(pinPulseWidth);
		auto phaseMod = getBuffer(pinPhaseMod);
		auto syncIn = getBuffer(pinSyncIn);
		auto syncPitch = getBuffer(pinSyncPitch);
		auto audioOut = getBuffer(pinAudioOut);

		for (int sf = sampleFrames; sf > 0; --sf)
		{

                if (*pitch != prev_tuning && *pitch>=-1.0f )
                {
                prev_tuning = *pitch;
                float tuning2=*pitch*10.0f;
                if(tuning2>=VoltLimit)tuning2=VoltLimit;//10,10.33,10.5

                vh=4360.0;
                vh_ikwH=1;
                if(tuning2>=0.0f)
                {
                    if(tuning2<knbh_RD10 )
                    {
                    double kw_tune=tuning2/knbh_RD;
                    int ikw=int(kw_tune);
                    kw=kw_tune-ikw;
                    vh_ikwH=0;
                    vh=4360+ikw*table_size_RD;
                    }
                    else
                    vh=ikwH;//ikwH=(4360+int(knbh_RD10/knbh_RD)*table_size_RD); last upper wavetable
                }

                double fvoltconv=10000.0f+(tuning2*1000.0f);
                int voltconv=int(fvoltconv);
                double fract_voltconv=fvoltconv-double(voltconv);
                FreqInc =volt_tbl[voltconv]+(fract_voltconv*(volt_tbl[voltconv+1]-volt_tbl[voltconv]));
                }

                double PM=-*phaseMod;
                if(PM<-1.0)PM=-1.0;
                if(PM>1.0)PM=1.0;


                if(pinResetMode==1 || pinResetMode==2)
                {
                    if (msync<=0.0f && *syncIn>0.0f)t = 0;
                }

                double Pht=t+PM;
                //Pht -= bitwiseOrZero(Pht);
                Pht = warp2(Pht);

                double s=Pht*size_end+vh;//size_end = 2048, VH is the position in data
                int ints=int(s);
                double fracts=s-double(ints);
                int intSup=ints+table_size_RD;


                //double y = (std::sin(TWO_PI *Pht))*0.5;

                double y;
                if(vh_ikwH==0)
                {
                double wav_inf = wav_tbl[ints]+(fracts*(wav_tbl[ints+1]-wav_tbl[ints]));
                double wav_sup = wav_tbl[intSup]+(fracts*(wav_tbl[intSup+1]-wav_tbl[intSup]));
                y =((wav_sup-wav_inf)*kw)+wav_inf;

                }
                else
                {
                y = wav_tbl[ints]+(fracts*(wav_tbl[ints+1]-wav_tbl[ints]));
                }

                t += FreqInc;
                t = bitwise2(t);

                yp6 = y + fp6 * ( yp6 - y );// LP
                //yp6b = yp6 + fp6b * ( yp6b - yp6 );//HP
                *audioOut =float(yp6*test);

                msync=*syncIn;

			++pitch;
			++pulseWidth;
			++phaseMod;
			++syncIn;
			++syncPitch;
			++audioOut;
		}
}
void subProcessRampNoSync(int sampleFrames)
{
		auto pitch = getBuffer(pinPitch);
		auto pulseWidth = getBuffer(pinPulseWidth);
		auto phaseMod = getBuffer(pinPhaseMod);
		auto syncIn = getBuffer(pinSyncIn);
		auto syncPitch = getBuffer(pinSyncPitch);
		auto audioOut = getBuffer(pinAudioOut);

		for (int sf = sampleFrames; sf > 0; --sf)
		{

                if (*pitch != prev_tuning && *pitch>=-1.0f )
                {
                prev_tuning = *pitch;
                float tuning2=*pitch*10.0f;
                if(tuning2>=VoltLimit)tuning2=VoltLimit;//10,10.33,10.5

                vh=4360.0;
                vh_ikwH=1;
                if(tuning2>=0.0f)
                {
                    if(tuning2<knbh_RD10 )
                    {
                    double kw_tune=tuning2/knbh_RD;
                    int ikw=int(kw_tune);
                    kw=kw_tune-ikw;
                    vh_ikwH=0;
                    vh=4360+ikw*table_size_RD;
                    }
                    else
                    vh=ikwH;
                }

                double fvoltconv=10000.0f+(tuning2*1000.0f);
                int voltconv=int(fvoltconv);
                double fract_voltconv=fvoltconv-double(voltconv);
                FreqInc =volt_tbl[voltconv]+(fract_voltconv*(volt_tbl[voltconv+1]-volt_tbl[voltconv]));
                }

                double PM=-*phaseMod;
                if(PM<-1.0)PM=-1.0;
                if(PM>1.0)PM=1.0;


                if(pinResetMode==1 || pinResetMode==2)
                {
                    if (msync<=0.0f && *syncIn>0.0f)t = 0;
                }

                double Pht=t+PM;
                //Pht -= bitwiseOrZero(Pht);
                Pht = warp2(Pht);

                double s=Pht*size_end+vh;//size_end = 2048, VH is the position in data
                int ints=int(s);
                double fracts=s-double(ints);
                int intSup=ints+table_size_RD;

                double y;
                if(vh_ikwH==0)
                {
                double wav_inf = wav_tbl2[ints]+(fracts*(wav_tbl2[ints+1]-wav_tbl2[ints]));
                double wav_sup = wav_tbl2[intSup]+(fracts*(wav_tbl2[intSup+1]-wav_tbl2[intSup]));
                y =((wav_sup-wav_inf)*kw)+wav_inf;

                }
                else
                {
                y = wav_tbl2[ints]+(fracts*(wav_tbl2[ints+1]-wav_tbl2[ints]));
                }

                t += FreqInc;
                t = bitwise2(t);

                yp6 = y + fp6 * ( yp6 - y );// LP
                //yp6b = yp6 + fp6b * ( yp6b - yp6 );//HP
                *audioOut =float(yp6*test2);

                msync=*syncIn;

			++pitch;
			++pulseWidth;
			++phaseMod;
			++syncIn;
			++syncPitch;
			++audioOut;
		}
}
void subProcessSawNoSync(int sampleFrames)
{
		auto pitch = getBuffer(pinPitch);
		auto pulseWidth = getBuffer(pinPulseWidth);
		auto phaseMod = getBuffer(pinPhaseMod);
		auto syncIn = getBuffer(pinSyncIn);
		auto syncPitch = getBuffer(pinSyncPitch);
		auto audioOut = getBuffer(pinAudioOut);

		for (int sf = sampleFrames; sf > 0; --sf)
		{

                if (*pitch != prev_tuning && *pitch>=-1.0f )
                {
                prev_tuning = *pitch;
                float tuning2=*pitch*10.0f;
                if(tuning2>=VoltLimit)tuning2=VoltLimit;//10,10.33,10.5

                vh=4360.0;
                vh_ikwH=1;
                if(tuning2>=0.0f)
                {
                    if(tuning2<knbh_RD10 )
                    {
                    double kw_tune=tuning2/knbh_RD;
                    int ikw=int(kw_tune);
                    kw=kw_tune-ikw;
                    vh_ikwH=0;
                    vh=4360+ikw*table_size_RD;
                    }
                    else
                    vh=ikwH;
                }

                double fvoltconv=10000.0f+(tuning2*1000.0f);
                int voltconv=int(fvoltconv);
                double fract_voltconv=fvoltconv-double(voltconv);
                FreqInc =volt_tbl[voltconv]+(fract_voltconv*(volt_tbl[voltconv+1]-volt_tbl[voltconv]));
                }

                double PM=-*phaseMod;
                if(PM<-1.0)PM=-1.0;
                if(PM>1.0)PM=1.0;


                if(pinResetMode==1 || pinResetMode==2)
                {
                    if (msync<=0.0f && *syncIn>0.0f)t = 0;
                }


                double Pht=t+PM;
                //Pht -= bitwiseOrZero(Pht);
                Pht = warp2(Pht);


                double s=Pht*size_end+vh;//size_end = 2048, VH is the position in data
                int ints=int(s);
                double fracts=s-double(ints);
                int intSup=ints+table_size_RD;

                double y;
                if(vh_ikwH==0)
                {
                double wav_inf = wav_tbl2[ints]+(fracts*(wav_tbl2[ints+1]-wav_tbl2[ints]));
                double wav_sup = wav_tbl2[intSup]+(fracts*(wav_tbl2[intSup+1]-wav_tbl2[intSup]));
                y =((wav_sup-wav_inf)*kw)+wav_inf;

                }
                else
                {
                y = wav_tbl2[ints]+(fracts*(wav_tbl2[ints+1]-wav_tbl2[ints]));
                }

                t += FreqInc;
                t = bitwise2(t);
                //t = bitwise2(t);

                y=-y;
                yp6 = y + fp6 * ( yp6 - y );// LP
                //yp6b = yp6 + fp6b * ( yp6b - yp6 );//HP
                *audioOut =float(yp6*test2);

                msync=*syncIn;

			++pitch;
			++pulseWidth;
			++phaseMod;
			++syncIn;
			++syncPitch;
			++audioOut;
		}
}
void subProcessTriNoSync(int sampleFrames)
{
		auto pitch = getBuffer(pinPitch);
		auto pulseWidth = getBuffer(pinPulseWidth);
		auto phaseMod = getBuffer(pinPhaseMod);
		auto syncIn = getBuffer(pinSyncIn);
		auto syncPitch = getBuffer(pinSyncPitch);
		auto audioOut = getBuffer(pinAudioOut);

		for (int sf = sampleFrames; sf > 0; --sf)
		{

                if (*pitch != prev_tuning && *pitch>=-1.0f )
                {
                prev_tuning = *pitch;
                float tuning2=*pitch*10.0f;
                if(tuning2>=VoltLimit)tuning2=VoltLimit;//10,10.33,10.5

                vh=4360.0;
                vh_ikwH=1;
                if(tuning2>=0.0f)
                {
                    if(tuning2<knbh_RD10 )
                    {
                    double kw_tune=tuning2/knbh_RD;
                    int ikw=int(kw_tune);
                    kw=kw_tune-ikw;
                    vh_ikwH=0;
                    vh=4360+ikw*table_size_RD;
                    }
                    else
                    vh=ikwH;
                }

                double fvoltconv=10000.0f+(tuning2*1000.0f);
                int voltconv=int(fvoltconv);
                double fract_voltconv=fvoltconv-double(voltconv);
                FreqInc =volt_tbl[voltconv]+(fract_voltconv*(volt_tbl[voltconv+1]-volt_tbl[voltconv]));
                }

                double PM=-*phaseMod;
                if(PM<-1.0)PM=-1.0;
                if(PM>1.0)PM=1.0;

                if(pinResetMode==1 || pinResetMode==2)
                {
                    if (msync<=0.0f && *syncIn>0.0f)t = 0;
                }

                double Pht=t+PM;
                //Pht -= bitwiseOrZero(Pht);
                Pht = warp2(Pht);

                double s=Pht*size_end+vh;//size_end = 2048, VH is the position in data
                int ints=int(s);
                double fracts=s-double(ints);
                int intSup=ints+table_size_RD;

                double y;
                if(vh_ikwH==0)
                {
                double wav_inf = wav_tbl3[ints]+(fracts*(wav_tbl3[ints+1]-wav_tbl3[ints]));
                double wav_sup = wav_tbl3[intSup]+(fracts*(wav_tbl3[intSup+1]-wav_tbl3[intSup]));
                y =((wav_sup-wav_inf)*kw)+wav_inf;

                }
                else
                {
                y = wav_tbl3[ints]+(fracts*(wav_tbl3[ints+1]-wav_tbl3[ints]));
                }

                t += FreqInc;
                t = bitwise2(t);

                yp6 = y + fp6 * ( yp6 - y );// LP
                //yp6b = yp6 + fp6b * ( yp6b - yp6 );//HP
                *audioOut =float(yp6*test3);

                msync=*syncIn;

			++pitch;
			++pulseWidth;
			++phaseMod;
			++syncIn;
			++syncPitch;
			++audioOut;
		}
}
void subProcessPulseNoSync(int sampleFrames)
{

		auto pitch = getBuffer(pinPitch);
		auto pulseWidth = getBuffer(pinPulseWidth);
		auto phaseMod = getBuffer(pinPhaseMod);
		auto syncIn = getBuffer(pinSyncIn);
		auto syncPitch = getBuffer(pinSyncPitch);
		auto audioOut = getBuffer(pinAudioOut);
		auto level = getBuffer(pinPwLevel);

		for (int sf = sampleFrames; sf > 0; --sf)
		{

                if (*pitch != prev_tuning && *pitch>=-1.0f )
                {
                prev_tuning = *pitch;
                float tuning2=*pitch*10.0f;
                if(tuning2>=VoltLimit)tuning2=VoltLimit;//10,10.33,10.5

                vh=4360.0;
                vh_ikwH=1;
                if(tuning2>=0.0f)
                {
                    if(tuning2<knbh_RD10 )
                    {
                    double kw_tune=tuning2/knbh_RD;
                    int ikw=int(kw_tune);
                    kw=kw_tune-ikw;
                    vh_ikwH=0;
                    vh=4360+ikw*table_size_RD;
                    }
                    else
                    vh=ikwH;
                }

                double fvoltconv=10000.0f+(tuning2*1000.0f);
                int voltconv=int(fvoltconv);
                double fract_voltconv=fvoltconv-double(voltconv);
                FreqInc =volt_tbl[voltconv]+(fract_voltconv*(volt_tbl[voltconv+1]-volt_tbl[voltconv]));
                }

                double PW=0.5-(-*pulseWidth*0.5);
                if(PW<0.03)PW=0.03;
                if(PW>0.97)PW=0.97;

                double PM=-*phaseMod;
                if(PM<-1.0)PM=-1.0;
                if(PM>1.0)PM=1.0;


                if(pinResetMode==1 || pinResetMode==2)
                {
                    if (msync<=0.0f && *syncIn>0.0f) t = 0;
                }


                //for (int j=1; j<2+1; j++)
                //{


                    //for (int i=1; i<loopI+1; i++)
                    //{


                        //if(pinSyncMode==1 && Mt < FreqIncSync)t = Mt*(FreqInc/FreqIncSync);


                        double Pht=t+PM;
                        //Pht -= bitwiseOrZero(Pht);
                        Pht = warp2(Pht);

                        double s=Pht*size_end+vh;//size_end = 2048, VH is the position in data
                        int ints=int(s);
                        double fracts=s-double(ints);
                        int intSup=ints+table_size_RD;

                        double Pht2=t+PM+PW;
                        //Pht2 -= bitwiseOrZero(Pht2);
                        Pht2 = warp2(Pht2);

                        double s2=Pht2*size_end+vh;//size_end = 2048, VH is the position in data
                        int ints2=int(s2);
                        double fracts2=s2-double(ints2);
                        int intSup2=ints2+table_size_RD;

                        double y1;
                        double y2;
                        if(vh_ikwH==0)
                        {
                        double wav_inf = wav_tbl2[ints]+(fracts*(wav_tbl2[ints+1]-wav_tbl2[ints]));
                        double wav_sup = wav_tbl2[intSup]+(fracts*(wav_tbl2[intSup+1]-wav_tbl2[intSup]));
                        y1 =((wav_sup-wav_inf)*kw)+wav_inf;
                        wav_inf = wav_tbl2[ints2]+(fracts2*(wav_tbl2[ints2+1]-wav_tbl2[ints2]));
                        wav_sup = wav_tbl2[intSup2]+(fracts2*(wav_tbl2[intSup2+1]-wav_tbl2[intSup2]));
                        y2 =((wav_sup-wav_inf)*kw)+wav_inf;
                        }
                        else
                        {
                        y1 = wav_tbl2[ints]+(fracts*(wav_tbl2[ints+1]-wav_tbl2[ints]));
                        y2 = wav_tbl2[ints2]+(fracts2*(wav_tbl2[ints2+1]-wav_tbl2[ints2]));
                        }


                        double y =((-y2-y1)*0.5)+y1;


                        t += FreqInc;
                        t = bitwise2(t);

                        yp6 = y + fp6 * ( yp6 - y );// LP
                        yp6b = yp6 + fp6b * ( yp6b - yp6 );//HP
                        *audioOut = float(*level*test2*(yp6-(yp6b*hpPw))+(PwDc*(-PW+0.5)));

                        msync=*syncIn;

			++pitch;
			++pulseWidth;
			++phaseMod;
			++syncIn;
			++syncPitch;
			++audioOut;
            ++level;
		}
}
void subProcessW2W3NoSync(int sampleFrames)
{

		auto pitch = getBuffer(pinPitch);
		auto pulseWidth = getBuffer(pinPulseWidth);
		auto phaseMod = getBuffer(pinPhaseMod);
		auto syncIn = getBuffer(pinSyncIn);
		auto syncPitch = getBuffer(pinSyncPitch);
		auto audioOut = getBuffer(pinAudioOut);

		for (int sf = sampleFrames; sf > 0; --sf)
		{

                if (*pitch != prev_tuning && *pitch>=-1.0f )
                {
                prev_tuning = *pitch;
                float tuning2=*pitch*10.0f;
                if(tuning2>=VoltLimit)tuning2=VoltLimit;//10,10.33,10.5

                vh=4360.0;
                vh_ikwH=1;
                if(tuning2>=0.0f)
                {
                    if(tuning2<knbh_RD10 )
                    {
                    double kw_tune=tuning2/knbh_RD;
                    int ikw=int(kw_tune);
                    kw=kw_tune-ikw;
                    vh_ikwH=0;
                    vh=4360+ikw*table_size_RD;
                    }
                    else
                    vh=ikwH;
                }

                double fvoltconv=10000.0f+(tuning2*1000.0f);
                int voltconv=int(fvoltconv);
                double fract_voltconv=fvoltconv-double(voltconv);
                FreqInc =volt_tbl[voltconv]+(fract_voltconv*(volt_tbl[voltconv+1]-volt_tbl[voltconv]));
                }

                double Mix=*pulseWidth;
                if(Mix<-1.0)Mix=-1.0;
                if(Mix>1.0)Mix=1.0;

                double PM=-*phaseMod;
                if(PM<-1.0)PM=-1.0;
                if(PM>1.0)PM=1.0;


                if(pinResetMode==1 || pinResetMode==2)
                {
                    if (msync<=0.0f && *syncIn>0.0f) t = 0;
                }


                //for (int j=1; j<2+1; j++)
                //{


                    //for (int i=1; i<loopI+1; i++)
                    //{


                        //if(pinSyncMode==1 && Mt < FreqIncSync)t = Mt*(FreqInc/FreqIncSync);


                        double Pht=t+PM;
                        //Pht -= bitwiseOrZero(Pht);
                        Pht = warp2(Pht);

                        double s=Pht*size_end+vh;//size_end = 2048, VH is the position in data
                        int ints=int(s);
                        double fracts=s-double(ints);
                        int intSup=ints+table_size_RD;

                        double y1;
                        double y2;
                        if(vh_ikwH==0)
                        {
                        double wav_inf = wav_tbl2[ints]+(fracts*(wav_tbl2[ints+1]-wav_tbl2[ints]));
                        double wav_sup = wav_tbl2[intSup]+(fracts*(wav_tbl2[intSup+1]-wav_tbl2[intSup]));
                        y1 =((wav_sup-wav_inf)*kw)+wav_inf;
                        wav_inf = wav_tbl3[ints]+(fracts*(wav_tbl3[ints+1]-wav_tbl3[ints]));
                        wav_sup = wav_tbl3[intSup]+(fracts*(wav_tbl3[intSup+1]-wav_tbl3[intSup]));
                        y2 =((wav_sup-wav_inf)*kw)+wav_inf;
                        }
                        else
                        {
                        y1 = wav_tbl2[ints]+(fracts*(wav_tbl2[ints+1]-wav_tbl2[ints]));
                        y2 = wav_tbl3[ints]+(fracts*(wav_tbl3[ints+1]-wav_tbl3[ints]));
                        }

                        double y =((y2-y1)*Mix)+y1;


                        t += FreqInc;
                        t = bitwise2(t);

                        yp6 = y + fp6 * ( yp6 - y );// LP
                        yp6b = yp6 + fp6b * ( yp6b - yp6 );//HP
                        *audioOut = float(test2*test3*(yp6-(yp6b*hp)));

                        msync=*syncIn;

			++pitch;
			++pulseWidth;
			++phaseMod;
			++syncIn;
			++syncPitch;
			++audioOut;
		}
}
void subProcessSine(int sampleFrames)
{
		auto pitch = getBuffer(pinPitch);
		auto pulseWidth = getBuffer(pinPulseWidth);
		auto phaseMod = getBuffer(pinPhaseMod);
		auto syncIn = getBuffer(pinSyncIn);
		auto syncPitch = getBuffer(pinSyncPitch);
		auto audioOut = getBuffer(pinAudioOut);

		for (int sf = sampleFrames; sf > 0; --sf)
		{

                if (*pitch != prev_tuning && *pitch>=-1.0f )
                {
                prev_tuning = *pitch;
                float tuning2=*pitch*10.0f;
                if(tuning2>=VoltLimit)tuning2=VoltLimit;//10,10.33,10.5

                vh=4360.0;
                vh_ikwH=1;
                if(tuning2>=0.0f)
                {
                    if(tuning2<knbh_RD10 )
                    {
                    double kw_tune=tuning2/knbh_RD;
                    int ikw=int(kw_tune);
                    kw=kw_tune-ikw;
                    vh_ikwH=0;
                    vh=4360+ikw*table_size_RD;
                    }
                    else
                    vh=ikwH;
                }

                double fvoltconv=10000.0f+(tuning2*1000.0f);
                int voltconv=int(fvoltconv);
                double fract_voltconv=fvoltconv-double(voltconv);
                FreqInc =volt_tbl[voltconv]+(fract_voltconv*(volt_tbl[voltconv+1]-volt_tbl[voltconv]));
                FreqInc/=OverFactor;
                }

                if (*syncPitch != prev_tuning2 && *syncPitch>=-1.0f && pinSyncMode==1)
                {
                prev_tuning2 = *syncPitch;
                float tuning2=*syncPitch*10.0f;
                if(tuning2>=VoltLimit)tuning2=VoltLimit;

                double fvoltconv=10000.0f+(tuning2*1000.0f);
                int voltconv=int(fvoltconv);
                double fract_voltconv=fvoltconv-double(voltconv);
                FreqIncSync =volt_tbl[voltconv]+(fract_voltconv*(volt_tbl[voltconv+1]-volt_tbl[voltconv]));
                FreqIncSync/=OverFactor;
                }

                double PM=-*phaseMod;
                if(PM<-1.0)PM=-1.0;
                if(PM>1.0)PM=1.0;

                if(pinResetMode==1 || pinResetMode==2)
                {
                    if (msync<=0.0f && *syncIn>0.0f)Mt= t = 0;
                }

                for (int j=1; j<2+1; j++)
                {


                    for (int i=1; i<loopI+1; i++)
                    {


                        //if(pinSyncMode==1 && Mt < FreqIncSync)t = Mt*(FreqInc/FreqIncSync);


                        double Pht=t+PM;
                        //Pht -= bitwiseOrZero(Pht);
                        Pht = warp2(Pht);

                        double s=Pht*size_end+vh;//size_end = 2048, VH is the position in data
                        int ints=int(s);
                        double fracts=s-double(ints);
                        int intSup=ints+table_size_RD;

                        double y;
                        if(vh_ikwH==0)
                        {
                        double wav_inf = wav_tbl[ints]+(fracts*(wav_tbl[ints+1]-wav_tbl[ints]));
                        double wav_sup = wav_tbl[intSup]+(fracts*(wav_tbl[intSup+1]-wav_tbl[intSup]));
                        y =((wav_sup-wav_inf)*kw)+wav_inf;

                        }
                        else
                        {
                        y = wav_tbl[ints]+(fracts*(wav_tbl[ints+1]-wav_tbl[ints]));
                        }

                        t += FreqInc;
                        t = bitwise2(t);

                        Mt += FreqIncSync;
                        if (Mt>=1.0 && pinSyncMode==1)t=(FreqInc/FreqIncSync)*(Mt-1.0);
                        //Mt = bitwise2(Mt);
                        Mt = bitwise2(Mt);

                    double yo = y*test;
                    overA[i]=yo;

                    if(OverFactor==4)overA[i]=AiirD_2(yo);
                    if(OverFactor==8)overA[i]=AiirD_4(yo);
                    if(OverFactor==16)overA[i]=AiirD_8(yo);
                    }
                overB[j]=BiirD_2(overA[1]);
                }

                //lp+HP
                //yp6 = *in + fp6 * ( yp6 - *in );
                //yp6b = yp6 + fp6b * ( yp6b - yp6 );
                //*out = yp6-yp6b;

                double out = overB[1];
                yp6 = out + Lfp6 * ( yp6 - out );// LP
                yp6b = yp6 + fp6b * ( yp6b - yp6 );//HP
                *audioOut = float(test*(yp6-(yp6b*hp)));




                msync=*syncIn;

			++pitch;
			++pulseWidth;
			++phaseMod;
			++syncIn;
			++syncPitch;
			++audioOut;
		}
}
void subProcessRamp(int sampleFrames)
{
		auto pitch = getBuffer(pinPitch);
		auto pulseWidth = getBuffer(pinPulseWidth);
		auto phaseMod = getBuffer(pinPhaseMod);
		auto syncIn = getBuffer(pinSyncIn);
		auto syncPitch = getBuffer(pinSyncPitch);
		auto audioOut = getBuffer(pinAudioOut);

		for (int sf = sampleFrames; sf > 0; --sf)
		{

                if (*pitch != prev_tuning && *pitch>=-1.0f )
                {
                prev_tuning = *pitch;
                float tuning2=*pitch*10.0f;
                if(tuning2>=VoltLimit)tuning2=VoltLimit;//10,10.33,10.5

                vh=4360.0;
                vh_ikwH=1;
                if(tuning2>=0.0f)
                {
                    if(tuning2<knbh_RD10 )
                    {
                    double kw_tune=tuning2/knbh_RD;
                    int ikw=int(kw_tune);
                    kw=kw_tune-ikw;
                    vh_ikwH=0;
                    vh=4360+ikw*table_size_RD;
                    }
                    else
                    vh=ikwH;
                }

                double fvoltconv=10000.0f+(tuning2*1000.0f);
                int voltconv=int(fvoltconv);
                double fract_voltconv=fvoltconv-double(voltconv);
                FreqInc =volt_tbl[voltconv]+(fract_voltconv*(volt_tbl[voltconv+1]-volt_tbl[voltconv]));
                FreqInc/=OverFactor;
                }

                if (*syncPitch != prev_tuning2 && *syncPitch>=-1.0f && pinSyncMode==1)
                {
                prev_tuning2 = *syncPitch;
                float tuning2=*syncPitch*10.0f;
                if(tuning2>=VoltLimit)tuning2=VoltLimit;

                double fvoltconv=10000.0f+(tuning2*1000.0f);
                int voltconv=int(fvoltconv);
                double fract_voltconv=fvoltconv-double(voltconv);
                FreqIncSync =volt_tbl[voltconv]+(fract_voltconv*(volt_tbl[voltconv+1]-volt_tbl[voltconv]));
                FreqIncSync/=OverFactor;
                }

                double PM=-*phaseMod;
                if(PM<-1.0)PM=-1.0;
                if(PM>1.0)PM=1.0;

                if(pinResetMode==1 || pinResetMode==2)
                {
                    if (msync<=0.0f && *syncIn>0.0f)Mt= t = 0;
                }

                for (int j=1; j<2+1; j++)
                {


                    for (int i=1; i<loopI+1; i++)
                    {


                        //if(pinSyncMode==1 && Mt < FreqIncSync)t = Mt*(FreqInc/FreqIncSync);


                        double Pht=t+PM;
                        //Pht -= bitwiseOrZero(Pht);
                        Pht = warp2(Pht);

                        double s=Pht*size_end+vh;//size_end = 2048, VH is the position in data
                        int ints=int(s);
                        double fracts=s-double(ints);
                        int intSup=ints+table_size_RD;

                        double y;
                        if(vh_ikwH==0)
                        {
                        double wav_inf = wav_tbl2[ints]+(fracts*(wav_tbl2[ints+1]-wav_tbl2[ints]));
                        double wav_sup = wav_tbl2[intSup]+(fracts*(wav_tbl2[intSup+1]-wav_tbl2[intSup]));
                        y =((wav_sup-wav_inf)*kw)+wav_inf;

                        }
                        else
                        {
                        y = wav_tbl2[ints]+(fracts*(wav_tbl2[ints+1]-wav_tbl2[ints]));
                        }

                        t += FreqInc;
                        t = bitwise2(t);

                        Mt += FreqIncSync;
                        if (Mt>=1.0 && pinSyncMode==1)t=(FreqInc/FreqIncSync)*(Mt-1.0);
                        Mt = bitwise2(Mt);

                    overA[i]=y;

                    if(OverFactor==4)overA[i]=AiirD_2(y);
                    if(OverFactor==8)overA[i]=AiirD_4(y);
                    if(OverFactor==16)overA[i]=AiirD_8(y);
                    }
                overB[j]=BiirD_2(overA[1]);
                }

                double out = overB[1];
                yp6 = out + Lfp6 * ( yp6 - out );// LP
                yp6b = yp6 + fp6b * ( yp6b - yp6 );//HP
                *audioOut = float(test2*(yp6-(yp6b*hp)));

                msync=*syncIn;

			++pitch;
			++pulseWidth;
			++phaseMod;
			++syncIn;
			++syncPitch;
			++audioOut;
		}
}
void subProcessSaw(int sampleFrames)
{
		auto pitch = getBuffer(pinPitch);
		auto pulseWidth = getBuffer(pinPulseWidth);
		auto phaseMod = getBuffer(pinPhaseMod);
		auto syncIn = getBuffer(pinSyncIn);
		auto syncPitch = getBuffer(pinSyncPitch);
		auto audioOut = getBuffer(pinAudioOut);

		for (int sf = sampleFrames; sf > 0; --sf)
		{

                if (*pitch != prev_tuning && *pitch>=-1.0f )
                {
                prev_tuning = *pitch;
                float tuning2=*pitch*10.0f;
                if(tuning2>=VoltLimit)tuning2=VoltLimit;//10,10.33,10.5

                vh=4360.0;
                vh_ikwH=1;
                if(tuning2>=0.0f)
                {
                    if(tuning2<knbh_RD10 )
                    {
                    double kw_tune=tuning2/knbh_RD;
                    int ikw=int(kw_tune);
                    kw=kw_tune-ikw;
                    vh_ikwH=0;
                    vh=4360+ikw*table_size_RD;
                    }
                    else
                    vh=ikwH;
                }

                double fvoltconv=10000.0f+(tuning2*1000.0f);
                int voltconv=int(fvoltconv);
                double fract_voltconv=fvoltconv-double(voltconv);
                FreqInc =volt_tbl[voltconv]+(fract_voltconv*(volt_tbl[voltconv+1]-volt_tbl[voltconv]));
                FreqInc/=OverFactor;
                }

                if (*syncPitch != prev_tuning2 && *syncPitch>=-1.0f && pinSyncMode==1)
                {
                prev_tuning2 = *syncPitch;
                float tuning2=*syncPitch*10.0f;
                if(tuning2>=VoltLimit)tuning2=VoltLimit;

                double fvoltconv=10000.0f+(tuning2*1000.0f);
                int voltconv=int(fvoltconv);
                double fract_voltconv=fvoltconv-double(voltconv);
                FreqIncSync =volt_tbl[voltconv]+(fract_voltconv*(volt_tbl[voltconv+1]-volt_tbl[voltconv]));
                FreqIncSync/=OverFactor;
                }

                double PM=-*phaseMod;
                if(PM<-1.0)PM=-1.0;
                if(PM>1.0)PM=1.0;

                if(pinResetMode==1 || pinResetMode==2)
                {
                    if (msync<=0.0f && *syncIn>0.0f)Mt= t = 0;
                }

                for (int j=1; j<2+1; j++)
                {


                    for (int i=1; i<loopI+1; i++)
                    {

                        //if(pinSyncMode==1 && Mt < FreqIncSync)t = Mt*(FreqInc/FreqIncSync);

                        double Pht=t+PM;
                        //Pht -= bitwiseOrZero(Pht);
                        Pht = warp2(Pht);

                        double s=Pht*size_end+vh;//size_end = 2048, VH is the position in data
                        int ints=int(s);
                        double fracts=s-double(ints);
                        int intSup=ints+table_size_RD;

                        double y;
                        if(vh_ikwH==0)
                        {
                        double wav_inf = wav_tbl2[ints]+(fracts*(wav_tbl2[ints+1]-wav_tbl2[ints]));
                        double wav_sup = wav_tbl2[intSup]+(fracts*(wav_tbl2[intSup+1]-wav_tbl2[intSup]));
                        y =((wav_sup-wav_inf)*kw)+wav_inf;

                        }
                        else
                        {
                        y = wav_tbl2[ints]+(fracts*(wav_tbl2[ints+1]-wav_tbl2[ints]));
                        }

                        t += FreqInc;
                        t = bitwise2(t);

                        Mt += FreqIncSync;
                        if (Mt>=1.0 && pinSyncMode==1)t=(FreqInc/FreqIncSync)*(Mt-1.0);
                        Mt = bitwise2(Mt);


                    overA[i]=-y;

                    if(OverFactor==4)overA[i]=AiirD_2(-y);
                    if(OverFactor==8)overA[i]=AiirD_4(-y);
                    if(OverFactor==16)overA[i]=AiirD_8(-y);
                    }
                overB[j]=BiirD_2(overA[1]);
                }

                double out = overB[1];
                yp6 = out + Lfp6 * ( yp6 - out );// LP
                yp6b = yp6 + fp6b * ( yp6b - yp6 );//HP
                *audioOut = float(test2*(yp6-(yp6b*hp)));

                msync=*syncIn;

			++pitch;
			++pulseWidth;
			++phaseMod;
			++syncIn;
			++syncPitch;
			++audioOut;
		}
}
void subProcessTri(int sampleFrames)
{
		auto pitch = getBuffer(pinPitch);
		auto pulseWidth = getBuffer(pinPulseWidth);
		auto phaseMod = getBuffer(pinPhaseMod);
		auto syncIn = getBuffer(pinSyncIn);
		auto syncPitch = getBuffer(pinSyncPitch);
		auto audioOut = getBuffer(pinAudioOut);

		for (int sf = sampleFrames; sf > 0; --sf)
		{

                if (*pitch != prev_tuning && *pitch>=-1.0f )
                {
                prev_tuning = *pitch;
                float tuning2=*pitch*10.0f;
                if(tuning2>=VoltLimit)tuning2=VoltLimit;//10,10.33,10.5

                vh=4360.0;
                vh_ikwH=1;
                if(tuning2>=0.0f)
                {
                    if(tuning2<knbh_RD10 )
                    {
                    double kw_tune=tuning2/knbh_RD;
                    int ikw=int(kw_tune);
                    kw=kw_tune-ikw;
                    vh_ikwH=0;
                    vh=4360+ikw*table_size_RD;
                    }
                    else
                    vh=ikwH;
                }

                double fvoltconv=10000.0f+(tuning2*1000.0f);
                int voltconv=int(fvoltconv);
                double fract_voltconv=fvoltconv-double(voltconv);
                FreqInc =volt_tbl[voltconv]+(fract_voltconv*(volt_tbl[voltconv+1]-volt_tbl[voltconv]));
                FreqInc/=OverFactor;
                }

                if (*syncPitch != prev_tuning2 && *syncPitch>=-1.0f && pinSyncMode==1)
                {
                prev_tuning2 = *syncPitch;
                float tuning2=*syncPitch*10.0f;
                if(tuning2>=VoltLimit)tuning2=VoltLimit;

                double fvoltconv=10000.0f+(tuning2*1000.0f);
                int voltconv=int(fvoltconv);
                double fract_voltconv=fvoltconv-double(voltconv);
                FreqIncSync =volt_tbl[voltconv]+(fract_voltconv*(volt_tbl[voltconv+1]-volt_tbl[voltconv]));
                FreqIncSync/=OverFactor;
                }

                double PM=-*phaseMod;
                if(PM<-1.0)PM=-1.0;
                if(PM>1.0)PM=1.0;

                if(pinResetMode==1 || pinResetMode==2)
                {
                    if (msync<=0.0f && *syncIn>0.0f)Mt= t = 0;
                }

                for (int j=1; j<2+1; j++)
                {


                    for (int i=1; i<loopI+1; i++)
                    {


                        //if(pinSyncMode==1 && Mt < FreqIncSync)t = Mt*(FreqInc/FreqIncSync);


                        double Pht=t+PM;
                        //Pht -= bitwiseOrZero(Pht);
                        Pht = warp2(Pht);

                        double s=Pht*size_end+vh;//size_end = 2048, VH is the position in data
                        int ints=int(s);
                        double fracts=s-double(ints);
                        int intSup=ints+table_size_RD;

                        double y;
                        if(vh_ikwH==0)
                        {
                        double wav_inf = wav_tbl3[ints]+(fracts*(wav_tbl3[ints+1]-wav_tbl3[ints]));
                        double wav_sup = wav_tbl3[intSup]+(fracts*(wav_tbl3[intSup+1]-wav_tbl3[intSup]));
                        y =((wav_sup-wav_inf)*kw)+wav_inf;

                        }
                        else
                        {
                        y = wav_tbl3[ints]+(fracts*(wav_tbl3[ints+1]-wav_tbl3[ints]));
                        }

                        t += FreqInc;
                        t = bitwise2(t);

                        Mt += FreqIncSync;
                        if (Mt>=1.0 && pinSyncMode==1)t=(FreqInc/FreqIncSync)*(Mt-1.0);
                        Mt = bitwise2(Mt);



                    overA[i]=y;

                    if(OverFactor==4)overA[i]=AiirD_2(y);
                    if(OverFactor==8)overA[i]=AiirD_4(y);
                    if(OverFactor==16)overA[i]=AiirD_8(y);
                    }
                overB[j]=BiirD_2(overA[1]);
                }

                double out = overB[1];
                yp6 = out + Lfp6 * ( yp6 - out );// LP
                yp6b = yp6 + fp6b * ( yp6b - yp6 );//HP
                *audioOut = float(test3*(yp6-(yp6b*hp)));

                msync=*syncIn;

			++pitch;
			++pulseWidth;
			++phaseMod;
			++syncIn;
			++syncPitch;
			++audioOut;
		}
}
void subProcessPulse(int sampleFrames)
{
 		auto pitch = getBuffer(pinPitch);
		auto pulseWidth = getBuffer(pinPulseWidth);
		auto phaseMod = getBuffer(pinPhaseMod);
		auto syncIn = getBuffer(pinSyncIn);
		auto syncPitch = getBuffer(pinSyncPitch);
		auto audioOut = getBuffer(pinAudioOut);
		auto level = getBuffer(pinPwLevel);

		for (int sf = sampleFrames; sf > 0; --sf)
		{

                if (*pitch != prev_tuning && *pitch>=-1.0f )
                {
                prev_tuning = *pitch;
                float tuning2=*pitch*10.0f;
                if(tuning2>=VoltLimit)tuning2=VoltLimit;//10,10.33,10.5

                vh=4360.0;
                vh_ikwH=1;
                if(tuning2>=0.0f)
                {
                    if(tuning2<knbh_RD10 )
                    {
                    double kw_tune=tuning2/knbh_RD;
                    int ikw=int(kw_tune);
                    kw=kw_tune-ikw;
                    vh_ikwH=0;
                    vh=4360+ikw*table_size_RD;
                    }
                    else
                    vh=ikwH;
                }

                double fvoltconv=10000.0f+(tuning2*1000.0f);
                int voltconv=int(fvoltconv);
                double fract_voltconv=fvoltconv-double(voltconv);
                FreqInc =volt_tbl[voltconv]+(fract_voltconv*(volt_tbl[voltconv+1]-volt_tbl[voltconv]));
                FreqInc/=OverFactor;
                }

                if (*syncPitch != prev_tuning2 && *syncPitch>=-1.0f && pinSyncMode==1)
                {
                prev_tuning2 = *syncPitch;
                float tuning2=*syncPitch*10.0f;
                if(tuning2>=VoltLimit)tuning2=VoltLimit;

                double fvoltconv=10000.0f+(tuning2*1000.0f);
                int voltconv=int(fvoltconv);
                double fract_voltconv=fvoltconv-double(voltconv);
                FreqIncSync =volt_tbl[voltconv]+(fract_voltconv*(volt_tbl[voltconv+1]-volt_tbl[voltconv]));
                FreqIncSync/=OverFactor;
                }

                double PW=0.5-(-*pulseWidth*0.5);
                if(PW<0.03)PW=0.03;
                if(PW>0.97)PW=0.97;

                double PM=-*phaseMod;
                if(PM<-1.0)PM=-1.0;
                if(PM>1.0)PM=1.0;


                if(pinResetMode==1 || pinResetMode==2)
                {
                    if (msync<=0.0f && *syncIn>0.0f)Mt= t = 0;
                }


                for (int j=1; j<2+1; j++)
                {


                    for (int i=1; i<loopI+1; i++)
                    {


                        //if(pinSyncMode==1 && Mt < FreqIncSync)t = Mt*(FreqInc/FreqIncSync);


                        double Pht=t+PM;
                        //Pht -= bitwiseOrZero(Pht);
                        Pht = warp2(Pht);

                        double s=Pht*size_end+vh;//size_end = 2048, VH is the position in data
                        int ints=int(s);
                        double fracts=s-double(ints);
                        int intSup=ints+table_size_RD;

                        double Pht2=t+PM+PW;
                        //Pht2 -= bitwiseOrZero(Pht2);
                        Pht2 = warp2(Pht2);

                        double s2=Pht2*size_end+vh;//size_end = 2048, VH is the position in data
                        int ints2=int(s2);
                        double fracts2=s2-double(ints2);
                        int intSup2=ints2+table_size_RD;


                        //double y = (std::sin(TWO_PI *Pht))*0.5;

                        double y1;
                        double y2;
                        if(vh_ikwH==0)
                        {
                        double wav_inf = wav_tbl2[ints]+(fracts*(wav_tbl2[ints+1]-wav_tbl2[ints]));
                        double wav_sup = wav_tbl2[intSup]+(fracts*(wav_tbl2[intSup+1]-wav_tbl2[intSup]));
                        y1 =((wav_sup-wav_inf)*kw)+wav_inf;
                        wav_inf = wav_tbl2[ints2]+(fracts2*(wav_tbl2[ints2+1]-wav_tbl2[ints2]));
                        wav_sup = wav_tbl2[intSup2]+(fracts2*(wav_tbl2[intSup2+1]-wav_tbl2[intSup2]));
                        y2 =((wav_sup-wav_inf)*kw)+wav_inf;
                        }
                        else
                        {
                        y1 = wav_tbl2[ints]+(fracts*(wav_tbl2[ints+1]-wav_tbl2[ints]));
                        y2 = wav_tbl2[ints2]+(fracts2*(wav_tbl2[ints2+1]-wav_tbl2[ints2]));
                        }


                        double y =((-y2-y1)*0.5)+y1;

                        t += FreqInc;
                        t = bitwise2(t);

                        Mt += FreqIncSync;
                        if (Mt>=1.0 && pinSyncMode==1)t=(FreqInc/FreqIncSync)*(Mt-1.0);
                        Mt = bitwise2(Mt);

                    overA[i]=y;
                    if(OverFactor==4)overA[i]=AiirD_2(y);
                    if(OverFactor==8)overA[i]=AiirD_4(y);
                    if(OverFactor==16)overA[i]=AiirD_8(y);
                    }
                overB[j]=BiirD_2(overA[1]);
                }

                double out = overB[1];
                yp6 = out + Lfp6 * ( yp6 - out );// LP
                yp6b = yp6 + fp6b * ( yp6b - yp6 );//HP
                *audioOut = float(*level*test2*(yp6-(yp6b*hpPw))+(PwDc*(-PW+0.5)));

                msync=*syncIn;

			++pitch;
			++pulseWidth;
			++phaseMod;
			++syncIn;
			++syncPitch;
			++audioOut;
            ++level;
		}
}
void subProcessW2W3(int sampleFrames)
{
 		auto pitch = getBuffer(pinPitch);
		auto pulseWidth = getBuffer(pinPulseWidth);
		auto phaseMod = getBuffer(pinPhaseMod);
		auto syncIn = getBuffer(pinSyncIn);
		auto syncPitch = getBuffer(pinSyncPitch);
		auto audioOut = getBuffer(pinAudioOut);

		for (int sf = sampleFrames; sf > 0; --sf)
		{

                if (*pitch != prev_tuning && *pitch>=-1.0f )
                {
                prev_tuning = *pitch;
                float tuning2=*pitch*10.0f;
                if(tuning2>=VoltLimit)tuning2=VoltLimit;//10,10.33,10.5

                vh=4360.0;
                vh_ikwH=1;
                if(tuning2>=0.0f)
                {
                    if(tuning2<knbh_RD10 )
                    {
                    double kw_tune=tuning2/knbh_RD;
                    int ikw=int(kw_tune);
                    kw=kw_tune-ikw;
                    vh_ikwH=0;
                    vh=4360+ikw*table_size_RD;
                    }
                    else
                    vh=ikwH;
                }

                double fvoltconv=10000.0f+(tuning2*1000.0f);
                int voltconv=int(fvoltconv);
                double fract_voltconv=fvoltconv-double(voltconv);
                FreqInc =volt_tbl[voltconv]+(fract_voltconv*(volt_tbl[voltconv+1]-volt_tbl[voltconv]));
                FreqInc/=OverFactor;
                }

                if (*syncPitch != prev_tuning2 && *syncPitch>=-1.0f && pinSyncMode==1)
                {
                prev_tuning2 = *syncPitch;
                float tuning2=*syncPitch*10.0f;
                if(tuning2>=VoltLimit)tuning2=VoltLimit;

                double fvoltconv=10000.0f+(tuning2*1000.0f);
                int voltconv=int(fvoltconv);
                double fract_voltconv=fvoltconv-double(voltconv);
                FreqIncSync =volt_tbl[voltconv]+(fract_voltconv*(volt_tbl[voltconv+1]-volt_tbl[voltconv]));
                FreqIncSync/=OverFactor;
                }

                double Mix=*pulseWidth;
                if(Mix<-1.0)Mix=-1.0;
                if(Mix>1.0)Mix=1.0;

                double PM=-*phaseMod;
                if(PM<-1.0)PM=-1.0;
                if(PM>1.0)PM=1.0;


                if(pinResetMode==1 || pinResetMode==2)
                {
                    if (msync<=0.0f && *syncIn>0.0f)Mt= t = 0;
                }


                for (int j=1; j<2+1; j++)
                {


                    for (int i=1; i<loopI+1; i++)
                    {


                        //if(pinSyncMode==1 && Mt < FreqIncSync)t = Mt*(FreqInc/FreqIncSync);


                        double Pht=t+PM;
                        //Pht -= bitwiseOrZero(Pht);
                        Pht = warp2(Pht);

                        double s=Pht*size_end+vh;//size_end = 2048, VH is the position in data
                        int ints=int(s);
                        double fracts=s-double(ints);
                        int intSup=ints+table_size_RD;

                        double y1;
                        double y2;
                        if(vh_ikwH==0)
                        {
                        double wav_inf = wav_tbl2[ints]+(fracts*(wav_tbl2[ints+1]-wav_tbl2[ints]));
                        double wav_sup = wav_tbl2[intSup]+(fracts*(wav_tbl2[intSup+1]-wav_tbl2[intSup]));
                        y1 =((wav_sup-wav_inf)*kw)+wav_inf;
                        wav_inf = wav_tbl3[ints]+(fracts*(wav_tbl3[ints+1]-wav_tbl3[ints]));
                        wav_sup = wav_tbl3[intSup]+(fracts*(wav_tbl3[intSup+1]-wav_tbl3[intSup]));
                        y2 =((wav_sup-wav_inf)*kw)+wav_inf;
                        }
                        else
                        {
                        y1 = wav_tbl2[ints]+(fracts*(wav_tbl2[ints+1]-wav_tbl2[ints]));
                        y2 = wav_tbl3[ints]+(fracts*(wav_tbl3[ints+1]-wav_tbl3[ints]));
                        }

                        double y =((y2-y1)*Mix)+y1;

                        t += FreqInc;
                        t = bitwise2(t);

                        Mt += FreqIncSync;
                        if (Mt>=1.0 && pinSyncMode==1)t=(FreqInc/FreqIncSync)*(Mt-1.0);
                        Mt = bitwise2(Mt);

                    overA[i]=y;
                    if(OverFactor==4)overA[i]=AiirD_2(y);
                    if(OverFactor==8)overA[i]=AiirD_4(y);
                    if(OverFactor==16)overA[i]=AiirD_8(y);
                    }
                overB[j]=BiirD_2(overA[1]);
                }

                double out = overB[1];
                yp6 = out + Lfp6 * ( yp6 - out );// LP
                yp6b = yp6 + fp6b * ( yp6b - yp6 );//HP
                *audioOut = float(test3*test2*(yp6-(yp6b*hp)));

                msync=*syncIn;

			++pitch;
			++pulseWidth;
			++phaseMod;
			++syncIn;
			++syncPitch;
			++audioOut;
		}
}
void subProcessSineSyncExt(int sampleFrames)
{
		auto pitch = getBuffer(pinPitch);
		auto pulseWidth = getBuffer(pinPulseWidth);
		auto phaseMod = getBuffer(pinPhaseMod);
		auto syncIn = getBuffer(pinSyncIn);
		auto syncPitch = getBuffer(pinSyncPitch);
		auto audioOut = getBuffer(pinAudioOut);

		for (int sf = sampleFrames; sf > 0; --sf)
		{


                if (*pitch != prev_tuning && *pitch>=-1.0f )
                {
                prev_tuning = *pitch;
                float tuning2=*pitch*10.0f;
                if(tuning2>=VoltLimit)tuning2=VoltLimit;

                    vh=4360.0;
                    vh_ikwH=1;
                    if(tuning2>=0.0f)
                    {
                        if(tuning2<knbh_RD10 )
                        {
                        double kw_tune=tuning2/knbh_RD;
                        int ikw=int(kw_tune);
                        kw=kw_tune-ikw;
                        vh_ikwH=0;
                        vh=4360+ikw*table_size_RD;
                        }
                        else
                        vh=ikwH;
                    }

                double fvoltconv=10000.0f+(tuning2*1000.0f);
                int voltconv=int(fvoltconv);
                double fract_voltconv=fvoltconv-double(voltconv);
                FreqInc =volt_tbl[voltconv]+(fract_voltconv*(volt_tbl[voltconv+1]-volt_tbl[voltconv]));
                FreqInc/=OverFactor;
                }

                double PM=-*phaseMod;
                if(PM<-1.0)PM=-1.0;
                if(PM>1.0)PM=1.0;

                //(*syncIn - delay_inJ)/2;
                // It's to calculate the value between current slp (*in) and N-1 spl (delay_in) and this one is divised by sample factor.
                //Just to avoid the Up filter works on same values because it's IIR filter
                yS = *syncIn + SLp * ( yS - *syncIn );// fixed 440hz (SLp) -6 dB Low pass to avoid peaks on synchro signal, better results!
                yS2 = yS + SLp * ( yS2 - yS );// -12 dB...
                double SyncJ=(yS2 - delay_inJ)/2;

                for (int j=1; j<2+1; j++)
                {

                double upJ=(SyncJ*j)+delay_inJ;//increment the sample in value with each part of (spl-spl N-1)
                UoverB[j]=BiirU_2(upJ);// set the spl in IIR filter buffer

                    double SyncI=(UoverB[1] - delay_inI)/OverFactor/2;
                    for (int i=1; i<loopI+1; i++)
                    {

                        double upI=(SyncI*i)+delay_inI;
                        UoverA[i]=upI;
                        if(OverFactor==4)UoverA[i]=AiirU_2(upI);
                        if(OverFactor==8)UoverA[i]=AiirU_4(upI);
                        if(OverFactor==16)UoverA[i]=AiirU_8(upI);

                        //if (msync<0.0f && UoverA[i]>=0.0)t = 0;
                        double syncPrevious = msync;
                        double syncCurrent = UoverA[i];
                        if (syncPrevious < 0.0 && syncCurrent >= 0.0 && yS2 > 0.0)
                        {
                            double difference = (syncCurrent - syncPrevious);
                            double crossing = std::fmax(0.0,std::fmin(1.0,-syncPrevious / difference));
                            t = FreqInc * (1.0 - crossing);
                            //t = bitwise2(t);
                            t = bitwise2(t);
                        }
                        msync = syncCurrent;

                        double Pht=t+PM;
                        //Pht -= bitwiseOrZero(Pht);
                        Pht = warp2(Pht);

                        double s=Pht*size_end+vh;//size_end = 2048, VH is the position in data
                        int ints=int(s);
                        double fracts=s-double(ints);
                        int intSup=ints+table_size_RD;

                        double y;
                        if(vh_ikwH==0)
                        {
                        double wav_inf = wav_tbl[ints]+(fracts*(wav_tbl[ints+1]-wav_tbl[ints]));
                        double wav_sup = wav_tbl[intSup]+(fracts*(wav_tbl[intSup+1]-wav_tbl[intSup]));
                        y =((wav_sup-wav_inf)*kw)+wav_inf;

                        }
                        else
                        {
                        y = wav_tbl[ints]+(fracts*(wav_tbl[ints+1]-wav_tbl[ints]));
                        }

                        t += FreqInc;
                        //t = bitwise2(t);
                        t = bitwise2(t);


                        overA[i]=y;

                        if(OverFactor==4)overA[i]=AiirD_2(y);
                        if(OverFactor==8)overA[i]=AiirD_4(y);
                        if(OverFactor==16)overA[i]=AiirD_8(y);
                    }
                overB[j]=BiirD_2(overA[1]);
                delay_inI=UoverB[1];//spl N-1
                }

                double out = overB[1];
                yp6 = out + Lfp6 * ( yp6 - out );// LP
                yp6b = yp6 + fp6b * ( yp6b - yp6 );//HP
                *audioOut = float(test*(yp6-(yp6b*hp)));

                delay_inJ=yS2;//spl N-1

			++pitch;
			++pulseWidth;
			++phaseMod;
			++syncIn;
			++syncPitch;
			++audioOut;
		}
}
void subProcessRampSyncExt(int sampleFrames)
{
		auto pitch = getBuffer(pinPitch);
		auto pulseWidth = getBuffer(pinPulseWidth);
		auto phaseMod = getBuffer(pinPhaseMod);
		auto syncIn = getBuffer(pinSyncIn);
		auto syncPitch = getBuffer(pinSyncPitch);
		auto audioOut = getBuffer(pinAudioOut);

		for (int sf = sampleFrames; sf > 0; --sf)
		{


                if (*pitch != prev_tuning && *pitch>=-1.0f )
                {
                prev_tuning = *pitch;
                float tuning2=*pitch*10.0f;
                if(tuning2>=VoltLimit)tuning2=VoltLimit;

                    vh=4360.0;
                    vh_ikwH=1;
                    if(tuning2>=0.0f)
                    {
                        if(tuning2<knbh_RD10 )
                        {
                        double kw_tune=tuning2/knbh_RD;
                        int ikw=int(kw_tune);
                        kw=kw_tune-ikw;
                        vh_ikwH=0;
                        vh=4360+ikw*table_size_RD;
                        }
                        else
                        vh=ikwH;
                    }

                double fvoltconv=10000.0f+(tuning2*1000.0f);
                int voltconv=int(fvoltconv);
                double fract_voltconv=fvoltconv-double(voltconv);
                FreqInc =volt_tbl[voltconv]+(fract_voltconv*(volt_tbl[voltconv+1]-volt_tbl[voltconv]));
                FreqInc/=OverFactor;
                }

                double PM=-*phaseMod;
                if(PM<-1.0)PM=-1.0;
                if(PM>1.0)PM=1.0;

                //(*syncIn - delay_inJ)/2;
                // It's to calculate the value between current slp (*in) and N-1 spl (delay_in) and this one is divised by sample factor.
                //Just to avoid the Up filter works on same values because it's IIR filter
                yS = *syncIn + SLp * ( yS - *syncIn );// fixed 440hz (SLp) -6 dB Low pass to avoid peaks on synchro signal, better results!
                yS2 = yS + SLp * ( yS2 - yS );// -12 dB...
                double SyncJ=(yS2 - delay_inJ)/2;

                for (int j=1; j<2+1; j++)
                {

                double upJ=(SyncJ*j)+delay_inJ;//increment the sample in value with each part of (spl-spl N-1)
                UoverB[j]=BiirU_2(upJ);// set the spl in IIR filter buffer

                    double SyncI=(UoverB[1] - delay_inI)/OverFactor/2;
                    for (int i=1; i<loopI+1; i++)
                    {

                        double upI=(SyncI*i)+delay_inI;
                        UoverA[i]=upI;
                        if(OverFactor==4)UoverA[i]=AiirU_2(upI);
                        if(OverFactor==8)UoverA[i]=AiirU_4(upI);
                        if(OverFactor==16)UoverA[i]=AiirU_8(upI);

                        //if (msync<0.0f && UoverA[i]>=0.0)t = 0;
                        double syncPrevious = msync;
                        double syncCurrent = UoverA[i];
                        if (syncPrevious < 0.0 && syncCurrent >= 0.0 && yS2 > 0.0)
                        {
                            double difference = (syncCurrent - syncPrevious);
                            double crossing = std::fmax(0.0,std::fmin(1.0,-syncPrevious / difference));
                            t = FreqInc * (1.0 - crossing);
                            t = bitwise2(t);
                        }
                        msync = syncCurrent;

                        double Pht=t+PM;
                        //Pht -= bitwiseOrZero(Pht);
                        Pht = warp2(Pht);

                        double s=Pht*size_end+vh;//size_end = 2048, VH is the position in data
                        int ints=int(s);
                        double fracts=s-double(ints);
                        int intSup=ints+table_size_RD;

                        double y;
                        if(vh_ikwH==0)
                        {
                        double wav_inf = wav_tbl2[ints]+(fracts*(wav_tbl2[ints+1]-wav_tbl2[ints]));
                        double wav_sup = wav_tbl2[intSup]+(fracts*(wav_tbl2[intSup+1]-wav_tbl2[intSup]));
                        y =((wav_sup-wav_inf)*kw)+wav_inf;

                        }
                        else
                        {
                        y = wav_tbl2[ints]+(fracts*(wav_tbl2[ints+1]-wav_tbl2[ints]));
                        }

                        t += FreqInc;
                        t = bitwise2(t);

                        overA[i]=y;

                        if(OverFactor==4)overA[i]=AiirD_2(y);
                        if(OverFactor==8)overA[i]=AiirD_4(y);
                        if(OverFactor==16)overA[i]=AiirD_8(y);
                    }
                overB[j]=BiirD_2(overA[1]);
                delay_inI=UoverB[1];//spl N-1
                }

                double out = overB[1];
                yp6 = out + Lfp6 * ( yp6 - out );// LP
                yp6b = yp6 + fp6b * ( yp6b - yp6 );//HP
                *audioOut = float(test2*(yp6-(yp6b*hp)));

                delay_inJ=yS2;//spl N-1

			++pitch;
			++pulseWidth;
			++phaseMod;
			++syncIn;
			++syncPitch;
			++audioOut;
		}
}
void subProcessSawSyncExt(int sampleFrames)
{
		auto pitch = getBuffer(pinPitch);
		auto pulseWidth = getBuffer(pinPulseWidth);
		auto phaseMod = getBuffer(pinPhaseMod);
		auto syncIn = getBuffer(pinSyncIn);
		auto syncPitch = getBuffer(pinSyncPitch);
		auto audioOut = getBuffer(pinAudioOut);

		for (int sf = sampleFrames; sf > 0; --sf)
		{


                if (*pitch != prev_tuning && *pitch>=-1.0f )
                {
                prev_tuning = *pitch;
                float tuning2=*pitch*10.0f;
                if(tuning2>=VoltLimit)tuning2=VoltLimit;

                    vh=4360.0;
                    vh_ikwH=1;
                    if(tuning2>=0.0f)
                    {
                        if(tuning2<knbh_RD10 )
                        {
                        double kw_tune=tuning2/knbh_RD;
                        int ikw=int(kw_tune);
                        kw=kw_tune-ikw;
                        vh_ikwH=0;
                        vh=4360+ikw*table_size_RD;
                        }
                        else
                        vh=ikwH;
                    }

                double fvoltconv=10000.0f+(tuning2*1000.0f);
                int voltconv=int(fvoltconv);
                double fract_voltconv=fvoltconv-double(voltconv);
                FreqInc =volt_tbl[voltconv]+(fract_voltconv*(volt_tbl[voltconv+1]-volt_tbl[voltconv]));
                FreqInc/=OverFactor;
                }

                double PM=-*phaseMod;
                if(PM<-1.0)PM=-1.0;
                if(PM>1.0)PM=1.0;

                //(*syncIn - delay_inJ)/2;
                // It's to calculate the value between current slp (*in) and N-1 spl (delay_in) and this one is divised by sample factor.
                //Just to avoid the Up filter works on same values because it's IIR filter
                yS = *syncIn + SLp * ( yS - *syncIn );// fixed 440hz (SLp) -6 dB Low pass to avoid peaks on synchro signal, better results!
                yS2 = yS + SLp * ( yS2 - yS );// -12 dB...
                double SyncJ=(yS2 - delay_inJ)/2;

                for (int j=1; j<2+1; j++)
                {

                double upJ=(SyncJ*j)+delay_inJ;//increment the sample in value with each part of (spl-spl N-1)
                UoverB[j]=BiirU_2(upJ);// set the spl in IIR filter buffer

                    double SyncI=(UoverB[1] - delay_inI)/OverFactor/2;
                    for (int i=1; i<loopI+1; i++)
                    {

                        double upI=(SyncI*i)+delay_inI;
                        UoverA[i]=upI;
                        if(OverFactor==4)UoverA[i]=AiirU_2(upI);
                        if(OverFactor==8)UoverA[i]=AiirU_4(upI);
                        if(OverFactor==16)UoverA[i]=AiirU_8(upI);

                        //if (msync<0.0f && UoverA[i]>=0.0)t = 0;
                        double syncPrevious = msync;
                        double syncCurrent = UoverA[i];
                        if (syncPrevious < 0.0 && syncCurrent >= 0.0 && yS2 > 0.0)
                        {
                            double difference = (syncCurrent - syncPrevious);
                            double crossing = std::fmax(0.0,std::fmin(1.0,-syncPrevious / difference));
                            t = FreqInc * (1.0 - crossing);
                            t = bitwise2(t);
                        }
                        msync = syncCurrent;

                        double Pht=t+PM;
                        //Pht -= bitwiseOrZero(Pht);
                        Pht = warp2(Pht);

                        double s=Pht*size_end+vh;//size_end = 2048, VH is the position in data
                        int ints=int(s);
                        double fracts=s-double(ints);
                        int intSup=ints+table_size_RD;

                        double y;
                        if(vh_ikwH==0)
                        {
                        double wav_inf = wav_tbl2[ints]+(fracts*(wav_tbl2[ints+1]-wav_tbl2[ints]));
                        double wav_sup = wav_tbl2[intSup]+(fracts*(wav_tbl2[intSup+1]-wav_tbl2[intSup]));
                        y =((wav_sup-wav_inf)*kw)+wav_inf;

                        }
                        else
                        {
                        y = wav_tbl2[ints]+(fracts*(wav_tbl2[ints+1]-wav_tbl2[ints]));
                        }

                        t += FreqInc;
                        t = bitwise2(t);


                        overA[i]=-y;
                        if(OverFactor==4)overA[i]=AiirD_2(-y);
                        if(OverFactor==8)overA[i]=AiirD_4(-y);
                        if(OverFactor==16)overA[i]=AiirD_8(-y);
                    }
                overB[j]=BiirD_2(overA[1]);
                delay_inI=UoverB[1];//spl N-1
                }

                double out = overB[1];
                yp6 = out + Lfp6 * ( yp6 - out );// LP
                yp6b = yp6 + fp6b * ( yp6b - yp6 );//HP
                *audioOut = float(test2*(yp6-(yp6b*hp)));

                delay_inJ=yS2;//spl N-1

			++pitch;
			++pulseWidth;
			++phaseMod;
			++syncIn;
			++syncPitch;
			++audioOut;
		}
}
void subProcessTriSyncExt(int sampleFrames)
{
		auto pitch = getBuffer(pinPitch);
		auto pulseWidth = getBuffer(pinPulseWidth);
		auto phaseMod = getBuffer(pinPhaseMod);
		auto syncIn = getBuffer(pinSyncIn);
		auto syncPitch = getBuffer(pinSyncPitch);
		auto audioOut = getBuffer(pinAudioOut);

		for (int sf = sampleFrames; sf > 0; --sf)
		{


                if (*pitch != prev_tuning && *pitch>=-1.0f )
                {
                prev_tuning = *pitch;
                float tuning2=*pitch*10.0f;
                if(tuning2>=VoltLimit)tuning2=VoltLimit;

                    vh=4360.0;
                    vh_ikwH=1;
                    if(tuning2>=0.0f)
                    {
                        if(tuning2<knbh_RD10 )
                        {
                        double kw_tune=tuning2/knbh_RD;
                        int ikw=int(kw_tune);
                        kw=kw_tune-ikw;
                        vh_ikwH=0;
                        vh=4360+ikw*table_size_RD;
                        }
                        else
                        vh=ikwH;
                    }

                double fvoltconv=10000.0f+(tuning2*1000.0f);
                int voltconv=int(fvoltconv);
                double fract_voltconv=fvoltconv-double(voltconv);
                FreqInc =volt_tbl[voltconv]+(fract_voltconv*(volt_tbl[voltconv+1]-volt_tbl[voltconv]));
                FreqInc/=OverFactor;
                }

                double PM=-*phaseMod;
                if(PM<-1.0)PM=-1.0;
                if(PM>1.0)PM=1.0;

                //(*syncIn - delay_inJ)/2;
                // It's to calculate the value between current slp (*in) and N-1 spl (delay_in) and this one is divised by sample factor.
                //Just to avoid the Up filter works on same values because it's IIR filter
                yS = *syncIn + SLp * ( yS - *syncIn );// fixed 440hz (SLp) -6 dB Low pass to avoid peaks on synchro signal, better results!
                yS2 = yS + SLp * ( yS2 - yS );// -12 dB...
                double SyncJ=(yS2 - delay_inJ)/2;

                for (int j=1; j<2+1; j++)
                {

                double upJ=(SyncJ*j)+delay_inJ;//increment the sample in value with each part of (spl-spl N-1)
                UoverB[j]=BiirU_2(upJ);// set the spl in IIR filter buffer

                    double SyncI=(UoverB[1] - delay_inI)/OverFactor/2;
                    for (int i=1; i<loopI+1; i++)
                    {

                        double upI=(SyncI*i)+delay_inI;
                        UoverA[i]=upI;
                        if(OverFactor==4)UoverA[i]=AiirU_2(upI);
                        if(OverFactor==8)UoverA[i]=AiirU_4(upI);
                        if(OverFactor==16)UoverA[i]=AiirU_8(upI);

                        //if (msync<0.0f && UoverA[i]>=0.0)t = 0;
                        double syncPrevious = msync;
                        double syncCurrent = UoverA[i];
                        if (syncPrevious < 0.0 && syncCurrent >= 0.0 && yS2 > 0.0)
                        {
                            double difference = (syncCurrent - syncPrevious);
                            double crossing = std::fmax(0.0,std::fmin(1.0,-syncPrevious / difference));
                            t = FreqInc * (1.0 - crossing);
                            t = bitwise2(t);
                        }
                        msync = syncCurrent;

                        double Pht=t+PM;
                        //Pht -= bitwiseOrZero(Pht);
                        Pht = warp2(Pht);

                        double s=Pht*size_end+vh;//size_end = 2048, VH is the position in data
                        int ints=int(s);
                        double fracts=s-double(ints);
                        int intSup=ints+table_size_RD;

                        double y;
                        if(vh_ikwH==0)
                        {
                        double wav_inf = wav_tbl3[ints]+(fracts*(wav_tbl3[ints+1]-wav_tbl3[ints]));
                        double wav_sup = wav_tbl3[intSup]+(fracts*(wav_tbl3[intSup+1]-wav_tbl3[intSup]));
                        y =((wav_sup-wav_inf)*kw)+wav_inf;

                        }
                        else
                        {
                        y = wav_tbl3[ints]+(fracts*(wav_tbl3[ints+1]-wav_tbl3[ints]));
                        }

                        t += FreqInc;
                        t = bitwise2(t);

                        overA[i]=y;

                        if(OverFactor==4)overA[i]=AiirD_2(y);
                        if(OverFactor==8)overA[i]=AiirD_4(y);
                        if(OverFactor==16)overA[i]=AiirD_8(y);
                    }
                overB[j]=BiirD_2(overA[1]);
                delay_inI=UoverB[1];//spl N-1
                }

                double out = overB[1];
                yp6 = out + Lfp6 * ( yp6 - out );// LP
                yp6b = yp6 + fp6b * ( yp6b - yp6 );//HP
                *audioOut = float(test3*(yp6-(yp6b*hp)));

                delay_inJ=yS2;//spl N-1

			++pitch;
			++pulseWidth;
			++phaseMod;
			++syncIn;
			++syncPitch;
			++audioOut;
		}
}
void subProcessPulseSyncExt(int sampleFrames)
{
		auto pitch = getBuffer(pinPitch);
		auto pulseWidth = getBuffer(pinPulseWidth);
		auto phaseMod = getBuffer(pinPhaseMod);
		auto syncIn = getBuffer(pinSyncIn);
		auto syncPitch = getBuffer(pinSyncPitch);
		auto audioOut = getBuffer(pinAudioOut);
		auto level = getBuffer(pinPwLevel);

		for (int sf = sampleFrames; sf > 0; --sf)
		{


                if (*pitch != prev_tuning && *pitch>=-1.0f )
                {
                prev_tuning = *pitch;
                float tuning2=*pitch*10.0f;
                if(tuning2>=VoltLimit)tuning2=VoltLimit;

                    vh=4360.0;
                    vh_ikwH=1;
                    if(tuning2>=0.0f)
                    {
                        if(tuning2<knbh_RD10 )
                        {
                        double kw_tune=tuning2/knbh_RD;
                        int ikw=int(kw_tune);
                        kw=kw_tune-ikw;
                        vh_ikwH=0;
                        vh=4360+ikw*table_size_RD;
                        }
                        else
                        vh=ikwH;
                    }

                double fvoltconv=10000.0f+(tuning2*1000.0f);
                int voltconv=int(fvoltconv);
                double fract_voltconv=fvoltconv-double(voltconv);
                FreqInc =volt_tbl[voltconv]+(fract_voltconv*(volt_tbl[voltconv+1]-volt_tbl[voltconv]));
                FreqInc/=OverFactor;
                }

                double PW=0.5-(-*pulseWidth*0.5);
                if(PW<0.03)PW=0.03;
                if(PW>0.97)PW=0.97;

                double PM=-*phaseMod;
                if(PM<-1.0)PM=-1.0;
                if(PM>1.0)PM=1.0;

                //float PM=-(*phaseMod*0.5f);
                //if(PM<-0.5f)PM=-0.5f;
                //if(PM>0.5f)PM=0.5f;

                //float PM=(-*phaseMod+1.0f)*0.5f;
                //if(PM<0.0f)PM=0.0f;
                //if(PM>1.0f)PM=1.0f;

                //(*syncIn - delay_inJ)/2;
                // It's to calculate the value between current slp (*in) and N-1 spl (delay_in) and this one is divised by sample factor.
                //Just to avoid the Up filter works on same values because it's IIR filter
                yS = *syncIn + SLp * ( yS - *syncIn );// fixed 440hz (SLp) -6 dB Low pass to avoid peaks on synchro signal, better results!
                yS2 = yS + SLp * ( yS2 - yS );// -12 dB...
                double SyncJ=(yS2 - delay_inJ)/2;

                for (int j=1; j<2+1; j++)
                {

                double upJ=(SyncJ*j)+delay_inJ;//increment the sample in value with each part of (spl-spl N-1)
                UoverB[j]=BiirU_2(upJ);// set the spl in IIR filter buffer

                    double SyncI=(UoverB[1] - delay_inI)/OverFactor/2;
                    for (int i=1; i<loopI+1; i++)
                    {

                        double upI=(SyncI*i)+delay_inI;
                        UoverA[i]=upI;
                        if(OverFactor==4)UoverA[i]=AiirU_2(upI);
                        if(OverFactor==8)UoverA[i]=AiirU_4(upI);
                        if(OverFactor==16)UoverA[i]=AiirU_8(upI);

                        //if (msync<0.0f && UoverA[i]>=0.0)t = 0;
                        double syncPrevious = msync;
                        double syncCurrent = UoverA[i];
                        if (syncPrevious < 0.0 && syncCurrent >= 0.0 && yS2 > 0.0)
                        {
                            double difference = (syncCurrent - syncPrevious);
                            double crossing = std::fmax(0.0,std::fmin(1.0,-syncPrevious / difference));
                            t = FreqInc * (1.0 - crossing);
                            t = bitwise2(t);
                        }
                        msync = syncCurrent;

                        double Pht=t+PM;
                        //Pht -= bitwiseOrZero(Pht);
                        Pht = warp2(Pht);

                        double s=Pht*size_end+vh;//size_end = 2048, VH is the position in data
                        int ints=int(s);
                        double fracts=s-double(ints);
                        int intSup=ints+table_size_RD;

                        double Pht2=t+PM+PW;
                        //Pht2 -= bitwiseOrZero(Ph2);
                        Pht2 = warp2(Pht2);

                        double s2=Pht2*size_end+vh;//size_end = 2048, VH is the position in data
                        int ints2=int(s2);
                        double fracts2=s2-double(ints2);
                        int intSup2=ints2+table_size_RD;

                        double y1;
                        double y2;
                        if(vh_ikwH==0)
                        {
                        double wav_inf = wav_tbl2[ints]+(fracts*(wav_tbl2[ints+1]-wav_tbl2[ints]));
                        double wav_sup = wav_tbl2[intSup]+(fracts*(wav_tbl2[intSup+1]-wav_tbl2[intSup]));
                        y1 =((wav_sup-wav_inf)*kw)+wav_inf;
                        wav_inf = wav_tbl2[ints2]+(fracts2*(wav_tbl2[ints2+1]-wav_tbl2[ints2]));
                        wav_sup = wav_tbl2[intSup2]+(fracts2*(wav_tbl2[intSup2+1]-wav_tbl2[intSup2]));
                        y2 =((wav_sup-wav_inf)*kw)+wav_inf;
                        }
                        else
                        {
                        y1 = wav_tbl2[ints]+(fracts*(wav_tbl2[ints+1]-wav_tbl2[ints]));
                        y2 = wav_tbl2[ints2]+(fracts2*(wav_tbl2[ints2+1]-wav_tbl2[ints2]));
                        }

                        double y =((-y2-y1)*0.5)+y1;

                        t += FreqInc;
                        t = bitwise2(t);

                        overA[i]=y;

                        if(OverFactor==4)overA[i]=AiirD_2(y);
                        if(OverFactor==8)overA[i]=AiirD_4(y);
                        if(OverFactor==16)overA[i]=AiirD_8(y);
                    }
                overB[j]=BiirD_2(overA[1]);
                delay_inI=UoverB[1];//spl N-1
                }

                double out = overB[1];
                yp6 = out + Lfp6 * ( yp6 - out );// LP
                yp6b = yp6 + fp6b * ( yp6b - yp6 );//HP
                //*audioOut = float(*level*test2*(yp6-(yp6b*hpPw)-PW+0.5));
                *audioOut = float(*level*test2*(yp6-(yp6b*hpPw))+(PwDc*(-PW+0.5)));



                delay_inJ=yS2;//spl N-1

			++pitch;
			++pulseWidth;
			++phaseMod;
			++syncIn;
			++syncPitch;
			++audioOut;
			++level;
		}
}
void subProcessW2W3SyncExt(int sampleFrames)
{
		auto pitch = getBuffer(pinPitch);
		auto pulseWidth = getBuffer(pinPulseWidth);
		auto phaseMod = getBuffer(pinPhaseMod);
		auto syncIn = getBuffer(pinSyncIn);
		auto syncPitch = getBuffer(pinSyncPitch);
		auto audioOut = getBuffer(pinAudioOut);

		for (int sf = sampleFrames; sf > 0; --sf)
		{


                if (*pitch != prev_tuning && *pitch>=-1.0f )
                {
                prev_tuning = *pitch;
                float tuning2=*pitch*10.0f;
                if(tuning2>=VoltLimit)tuning2=VoltLimit;

                    vh=4360.0;
                    vh_ikwH=1;
                    if(tuning2>=0.0f)
                    {
                        if(tuning2<knbh_RD10 )
                        {
                        double kw_tune=tuning2/knbh_RD;
                        int ikw=int(kw_tune);
                        kw=kw_tune-ikw;
                        vh_ikwH=0;
                        vh=4360+ikw*table_size_RD;
                        }
                        else
                        vh=ikwH;
                    }

                double fvoltconv=10000.0f+(tuning2*1000.0f);
                int voltconv=int(fvoltconv);
                double fract_voltconv=fvoltconv-double(voltconv);
                FreqInc =volt_tbl[voltconv]+(fract_voltconv*(volt_tbl[voltconv+1]-volt_tbl[voltconv]));
                FreqInc/=OverFactor;
                }

                double Mix=*pulseWidth;
                if(Mix<-1.0)Mix=-1.0;
                if(Mix>1.0)Mix=1.0;

                double PM=-*phaseMod;
                if(PM<-1.0)PM=-1.0;
                if(PM>1.0)PM=1.0;

                //float PM=-(*phaseMod*0.5f);
                //if(PM<-0.5f)PM=-0.5f;
                //if(PM>0.5f)PM=0.5f;

                //float PM=(-*phaseMod+1.0f)*0.5f;
                //if(PM<0.0f)PM=0.0f;
                //if(PM>1.0f)PM=1.0f;

                //(*syncIn - delay_inJ)/2;
                // It's to calculate the value between current slp (*in) and N-1 spl (delay_in) and this one is divised by sample factor.
                //Just to avoid the Up filter works on same values because it's IIR filter
                yS = *syncIn + SLp * ( yS - *syncIn );// fixed 440hz (SLp) -6 dB Low pass to avoid peaks on synchro signal, better results!
                yS2 = yS + SLp * ( yS2 - yS );// -12 dB...
                double SyncJ=(yS2 - delay_inJ)/2;

                for (int j=1; j<2+1; j++)
                {

                double upJ=(SyncJ*j)+delay_inJ;//increment the sample in value with each part of (spl-spl N-1)
                UoverB[j]=BiirU_2(upJ);// set the spl in IIR filter buffer

                    double SyncI=(UoverB[1] - delay_inI)/OverFactor/2;
                    for (int i=1; i<loopI+1; i++)
                    {

                        double upI=(SyncI*i)+delay_inI;
                        UoverA[i]=upI;
                        if(OverFactor==4)UoverA[i]=AiirU_2(upI);
                        if(OverFactor==8)UoverA[i]=AiirU_4(upI);
                        if(OverFactor==16)UoverA[i]=AiirU_8(upI);

                        //if (msync<0.0f && UoverA[i]>=0.0)t = 0;
                        double syncPrevious = msync;
                        double syncCurrent = UoverA[i];
                        if (syncPrevious < 0.0 && syncCurrent >= 0.0 && yS2 > 0.0)
                        {
                            double difference = (syncCurrent - syncPrevious);
                            double crossing = std::fmax(0.0,std::fmin(1.0,-syncPrevious / difference));
                            t = FreqInc * (1.0 - crossing);
                            t = bitwise2(t);
                        }
                        msync = syncCurrent;

                        double Pht=t+PM;
                        //Pht -= bitwiseOrZero(Pht);
                        Pht = warp2(Pht);

                        double s=Pht*size_end+vh;//size_end = 2048, VH is the position in data
                        int ints=int(s);
                        double fracts=s-double(ints);
                        int intSup=ints+table_size_RD;

                        double y1;
                        double y2;
                        if(vh_ikwH==0)
                        {
                        double wav_inf = wav_tbl2[ints]+(fracts*(wav_tbl2[ints+1]-wav_tbl2[ints]));
                        double wav_sup = wav_tbl2[intSup]+(fracts*(wav_tbl2[intSup+1]-wav_tbl2[intSup]));
                        y1 =((wav_sup-wav_inf)*kw)+wav_inf;
                        wav_inf = wav_tbl3[ints]+(fracts*(wav_tbl3[ints+1]-wav_tbl3[ints]));
                        wav_sup = wav_tbl3[intSup]+(fracts*(wav_tbl3[intSup+1]-wav_tbl3[intSup]));
                        y2 =((wav_sup-wav_inf)*kw)+wav_inf;
                        }
                        else
                        {
                        y1 = wav_tbl2[ints]+(fracts*(wav_tbl2[ints+1]-wav_tbl2[ints]));
                        y2 = wav_tbl3[ints]+(fracts*(wav_tbl3[ints+1]-wav_tbl3[ints]));
                        }

                        double y =((y2-y1)*Mix)+y1;

                        t += FreqInc;
                        t = bitwise2(t);

                        overA[i]=y;

                        if(OverFactor==4)overA[i]=AiirD_2(y);
                        if(OverFactor==8)overA[i]=AiirD_4(y);
                        if(OverFactor==16)overA[i]=AiirD_8(y);
                    }
                overB[j]=BiirD_2(overA[1]);
                delay_inI=UoverB[1];//spl N-1
                }

                double out = overB[1];
                yp6 = out + Lfp6 * ( yp6 - out );// LP
                yp6b = yp6 + fp6b * ( yp6b - yp6 );//HP
                *audioOut = float(test3*test2*(yp6-(yp6b*hp)));

                delay_inJ=yS2;//spl N-1

			++pitch;
			++pulseWidth;
			++phaseMod;
			++syncIn;
			++syncPitch;
			++audioOut;
		}
}
void subProcessSineEco(int sampleFrames)
{
		auto pitch = getBuffer(pinPitch);
		auto pulseWidth = getBuffer(pinPulseWidth);
		auto phaseMod = getBuffer(pinPhaseMod);
		auto syncIn = getBuffer(pinSyncIn);
		auto syncPitch = getBuffer(pinSyncPitch);
		auto audioOut = getBuffer(pinAudioOut);

		for (int sf = sampleFrames; sf > 0; --sf)
		{

                if (*pitch != prev_tuning && *pitch>=-1.0f )
                {
                prev_tuning = *pitch;
                float tuning2=*pitch*10.0f;
                if(tuning2>=VoltLimit)tuning2=VoltLimit;//10,10.33,10.5

                vh=4360.0;
                //vh_ikwH=1;
                if(tuning2>=0.0f)
                {
                    if(tuning2<knbh_RD10 )
                    {
                    double kw_tune=tuning2/knbh_RD;
                    int ikw=int(kw_tune);
                    //kw=kw_tune-ikw;
                    //vh_ikwH=0;
                    vh=4360+ikw*table_size_RD;
                    }
                    else
                    vh=ikwH;
                }

                double fvoltconv=10000.0f+(tuning2*1000.0f);
                int voltconv=int(fvoltconv);
                double fract_voltconv=fvoltconv-double(voltconv);
                FreqInc =volt_tbl[voltconv]+(fract_voltconv*(volt_tbl[voltconv+1]-volt_tbl[voltconv]));
                FreqInc/=OverFactor;
                }

                if (*syncPitch != prev_tuning2 && *syncPitch>=-1.0f && pinSyncMode==1)
                {
                prev_tuning2 = *syncPitch;
                float tuning2=*syncPitch*10.0f;
                if(tuning2>=VoltLimit)tuning2=VoltLimit;

                double fvoltconv=10000.0f+(tuning2*1000.0f);
                int voltconv=int(fvoltconv);
                double fract_voltconv=fvoltconv-double(voltconv);
                FreqIncSync =volt_tbl[voltconv]+(fract_voltconv*(volt_tbl[voltconv+1]-volt_tbl[voltconv]));
                FreqIncSync/=OverFactor;
                }

                double PM=-*phaseMod;
                if(PM<-1.0)PM=-1.0;
                if(PM>1.0)PM=1.0;

                if(pinResetMode==1 || pinResetMode==2)
                {
                    if (msync<=0.0f && *syncIn>0.0f)Mt= t = 0;
                }

                for (int j=1; j<2+1; j++)
                {


                    for (int i=1; i<loopI+1; i++)
                    {


                        //if(pinSyncMode==1 && Mt < FreqIncSync)t = Mt*(FreqInc/FreqIncSync);


                        double Pht=t+PM;
                        //Pht -= bitwiseOrZero(Pht);
                        Pht = warp2(Pht);

                        double s=Pht*size_end+vh;//size_end = 2048, VH is the position in data
                        int ints=int(s);
                        double fracts=s-double(ints);

                        double y = wav_tbl[ints]+(fracts*(wav_tbl[ints+1]-wav_tbl[ints]));

                        t += FreqInc;
                        t = bitwise2(t);

                        Mt += FreqIncSync;
                        if (Mt>=1.0 && pinSyncMode==1)t=(FreqInc/FreqIncSync)*(Mt-1.0);
                        Mt = bitwise2(Mt);


                    double yo = y*test;
                    overA[i]=yo;

                    if(OverFactor==4)overA[i]=AiirD_2(yo);
                    if(OverFactor==8)overA[i]=AiirD_4(yo);
                    if(OverFactor==16)overA[i]=AiirD_8(yo);
                    }
                overB[j]=BiirD_2(overA[1]);
                }

                //lp+HP
                //yp6 = *in + fp6 * ( yp6 - *in );
                //yp6b = yp6 + fp6b * ( yp6b - yp6 );
                //*out = yp6-yp6b;

                double out = overB[1];
                yp6 = out + Lfp6 * ( yp6 - out );// LP
                yp6b = yp6 + fp6b * ( yp6b - yp6 );//HP
                *audioOut = float(test*(yp6-(yp6b*hp)));




                msync=*syncIn;

			++pitch;
			++pulseWidth;
			++phaseMod;
			++syncIn;
			++syncPitch;
			++audioOut;
		}
}
void subProcessRampEco(int sampleFrames)
{
		auto pitch = getBuffer(pinPitch);
		auto pulseWidth = getBuffer(pinPulseWidth);
		auto phaseMod = getBuffer(pinPhaseMod);
		auto syncIn = getBuffer(pinSyncIn);
		auto syncPitch = getBuffer(pinSyncPitch);
		auto audioOut = getBuffer(pinAudioOut);

		for (int sf = sampleFrames; sf > 0; --sf)
		{

                if (*pitch != prev_tuning && *pitch>=-1.0f )
                {
                prev_tuning = *pitch;
                float tuning2=*pitch*10.0f;
                if(tuning2>=VoltLimit)tuning2=VoltLimit;//10,10.33,10.5

                vh=4360.0;
                if(tuning2>=0.0f)
                {
                    if(tuning2<knbh_RD10 )
                    {
                    double kw_tune=tuning2/knbh_RD;
                    int ikw=int(kw_tune);
                    vh=4360+ikw*table_size_RD;
                    }
                    else
                    vh=ikwH;
                }

                double fvoltconv=10000.0f+(tuning2*1000.0f);
                int voltconv=int(fvoltconv);
                double fract_voltconv=fvoltconv-double(voltconv);
                FreqInc =volt_tbl[voltconv]+(fract_voltconv*(volt_tbl[voltconv+1]-volt_tbl[voltconv]));
                FreqInc/=OverFactor;
                }

                if (*syncPitch != prev_tuning2 && *syncPitch>=-1.0f && pinSyncMode==1)
                {
                prev_tuning2 = *syncPitch;
                float tuning2=*syncPitch*10.0f;
                if(tuning2>=VoltLimit)tuning2=VoltLimit;

                double fvoltconv=10000.0f+(tuning2*1000.0f);
                int voltconv=int(fvoltconv);
                double fract_voltconv=fvoltconv-double(voltconv);
                FreqIncSync =volt_tbl[voltconv]+(fract_voltconv*(volt_tbl[voltconv+1]-volt_tbl[voltconv]));
                FreqIncSync/=OverFactor;
                }

                double PM=-*phaseMod;
                if(PM<-1.0)PM=-1.0;
                if(PM>1.0)PM=1.0;

                if(pinResetMode==1 || pinResetMode==2)
                {
                    if (msync<=0.0f && *syncIn>0.0f)Mt= t = 0;
                }

                for (int j=1; j<2+1; j++)
                {


                    for (int i=1; i<loopI+1; i++)
                    {

                        //if(pinSyncMode==1 && Mt < FreqIncSync)t = Mt*(FreqInc/FreqIncSync);

                        double Pht=t+PM;
                        //Pht -= bitwiseOrZero(Pht);
                        Pht = warp2(Pht);

                        double s=Pht*size_end+vh;//size_end = 2048, VH is the position in data
                        int ints=int(s);
                        double fracts=s-double(ints);

                        double y = wav_tbl2[ints]+(fracts*(wav_tbl2[ints+1]-wav_tbl2[ints]));

                        t += FreqInc;
                        t = bitwise2(t);

                        Mt += FreqIncSync;
                        if (Mt>=1.0 && pinSyncMode==1)t=(FreqInc/FreqIncSync)*(Mt-1.0);
                        Mt = bitwise2(Mt);

                    overA[i]=y;

                    if(OverFactor==4)overA[i]=AiirD_2(y);
                    if(OverFactor==8)overA[i]=AiirD_4(y);
                    if(OverFactor==16)overA[i]=AiirD_8(y);
                    }
                overB[j]=BiirD_2(overA[1]);
                }

                double out = overB[1];
                yp6 = out + Lfp6 * ( yp6 - out );// LP
                yp6b = yp6 + fp6b * ( yp6b - yp6 );//HP
                *audioOut = float(test2*(yp6-(yp6b*hp)));

                msync=*syncIn;

			++pitch;
			++pulseWidth;
			++phaseMod;
			++syncIn;
			++syncPitch;
			++audioOut;
		}
}
void subProcessSawEco(int sampleFrames)
{
		auto pitch = getBuffer(pinPitch);
		auto pulseWidth = getBuffer(pinPulseWidth);
		auto phaseMod = getBuffer(pinPhaseMod);
		auto syncIn = getBuffer(pinSyncIn);
		auto syncPitch = getBuffer(pinSyncPitch);
		auto audioOut = getBuffer(pinAudioOut);

		for (int sf = sampleFrames; sf > 0; --sf)
		{

                if (*pitch != prev_tuning && *pitch>=-1.0f )
                {
                prev_tuning = *pitch;
                float tuning2=*pitch*10.0f;
                if(tuning2>=VoltLimit)tuning2=VoltLimit;//10,10.33,10.5

                vh=4360.0;
                if(tuning2>=0.0f)
                {
                    if(tuning2<knbh_RD10 )
                    {
                    double kw_tune=tuning2/knbh_RD;
                    int ikw=int(kw_tune);
                    vh=4360+ikw*table_size_RD;
                    }
                    else
                    vh=ikwH;
                }

                double fvoltconv=10000.0f+(tuning2*1000.0f);
                int voltconv=int(fvoltconv);
                double fract_voltconv=fvoltconv-double(voltconv);
                FreqInc =volt_tbl[voltconv]+(fract_voltconv*(volt_tbl[voltconv+1]-volt_tbl[voltconv]));
                FreqInc/=OverFactor;
                }

                if (*syncPitch != prev_tuning2 && *syncPitch>=-1.0f && pinSyncMode==1)
                {
                prev_tuning2 = *syncPitch;
                float tuning2=*syncPitch*10.0f;
                if(tuning2>=VoltLimit)tuning2=VoltLimit;

                double fvoltconv=10000.0f+(tuning2*1000.0f);
                int voltconv=int(fvoltconv);
                double fract_voltconv=fvoltconv-double(voltconv);
                FreqIncSync =volt_tbl[voltconv]+(fract_voltconv*(volt_tbl[voltconv+1]-volt_tbl[voltconv]));
                FreqIncSync/=OverFactor;
                }

                double PM=-*phaseMod;
                if(PM<-1.0)PM=-1.0;
                if(PM>1.0)PM=1.0;

                if(pinResetMode==1 || pinResetMode==2)
                {
                    if (msync<=0.0f && *syncIn>0.0f)Mt= t = 0;
                }

                for (int j=1; j<2+1; j++)
                {


                    for (int i=1; i<loopI+1; i++)
                    {

                        //if(pinSyncMode==1 && Mt < FreqIncSync)t = Mt*(FreqInc/FreqIncSync);

                        double Pht=t+PM;
                        //Pht -= bitwiseOrZero(Pht);
                        Pht = warp2(Pht);

                        double s=Pht*size_end+vh;//size_end = 2048, VH is the position in data
                        int ints=int(s);
                        double fracts=s-double(ints);

                        double y = wav_tbl2[ints]+(fracts*(wav_tbl2[ints+1]-wav_tbl2[ints]));

                        t += FreqInc;
                        t = bitwise2(t);

                        Mt += FreqIncSync;
                        if (Mt>=1.0 && pinSyncMode==1)t=(FreqInc/FreqIncSync)*(Mt-1.0);
                        Mt = bitwise2(Mt);


                    overA[i]=-y;

                    if(OverFactor==4)overA[i]=AiirD_2(-y);
                    if(OverFactor==8)overA[i]=AiirD_4(-y);
                    if(OverFactor==16)overA[i]=AiirD_8(-y);
                    }
                overB[j]=BiirD_2(overA[1]);
                }

                double out = overB[1];
                yp6 = out + Lfp6 * ( yp6 - out );// LP
                yp6b = yp6 + fp6b * ( yp6b - yp6 );//HP
                *audioOut = float(test2*(yp6-(yp6b*hp)));

                msync=*syncIn;

			++pitch;
			++pulseWidth;
			++phaseMod;
			++syncIn;
			++syncPitch;
			++audioOut;
		}
}
void subProcessTriEco(int sampleFrames)
{
		auto pitch = getBuffer(pinPitch);
		auto pulseWidth = getBuffer(pinPulseWidth);
		auto phaseMod = getBuffer(pinPhaseMod);
		auto syncIn = getBuffer(pinSyncIn);
		auto syncPitch = getBuffer(pinSyncPitch);
		auto audioOut = getBuffer(pinAudioOut);

		for (int sf = sampleFrames; sf > 0; --sf)
		{

                if (*pitch != prev_tuning && *pitch>=-1.0f )
                {
                prev_tuning = *pitch;
                float tuning2=*pitch*10.0f;
                if(tuning2>=VoltLimit)tuning2=VoltLimit;//10,10.33,10.5

                vh=4360.0;
                if(tuning2>=0.0f)
                {
                    if(tuning2<knbh_RD10 )
                    {
                    double kw_tune=tuning2/knbh_RD;
                    int ikw=int(kw_tune);
                    vh=4360+ikw*table_size_RD;
                    }
                    else
                    vh=ikwH;
                }

                double fvoltconv=10000.0f+(tuning2*1000.0f);
                int voltconv=int(fvoltconv);
                double fract_voltconv=fvoltconv-double(voltconv);
                FreqInc =volt_tbl[voltconv]+(fract_voltconv*(volt_tbl[voltconv+1]-volt_tbl[voltconv]));
                FreqInc/=OverFactor;
                }

                if (*syncPitch != prev_tuning2 && *syncPitch>=-1.0f && pinSyncMode==1)
                {
                prev_tuning2 = *syncPitch;
                float tuning2=*syncPitch*10.0f;
                if(tuning2>=VoltLimit)tuning2=VoltLimit;

                double fvoltconv=10000.0f+(tuning2*1000.0f);
                int voltconv=int(fvoltconv);
                double fract_voltconv=fvoltconv-double(voltconv);
                FreqIncSync =volt_tbl[voltconv]+(fract_voltconv*(volt_tbl[voltconv+1]-volt_tbl[voltconv]));
                FreqIncSync/=OverFactor;
                }

                double PM=-*phaseMod;
                if(PM<-1.0)PM=-1.0;
                if(PM>1.0)PM=1.0;

                if(pinResetMode==1 || pinResetMode==2)
                {
                    if (msync<=0.0f && *syncIn>0.0f)Mt= t = 0;
                }

                for (int j=1; j<2+1; j++)
                {


                    for (int i=1; i<loopI+1; i++)
                    {


                        //if(pinSyncMode==1 && Mt < FreqIncSync)t = Mt*(FreqInc/FreqIncSync);


                        double Pht=t+PM;
                        //Pht -= bitwiseOrZero(Pht);
                        Pht = warp2(Pht);

                        double s=Pht*size_end+vh;//size_end = 2048, VH is the position in data
                        int ints=int(s);
                        double fracts=s-double(ints);

                        double y = wav_tbl3[ints]+(fracts*(wav_tbl3[ints+1]-wav_tbl3[ints]));


                        t += FreqInc;
                        t = bitwise2(t);

                        Mt += FreqIncSync;
                        if (Mt>=1.0 && pinSyncMode==1)t=(FreqInc/FreqIncSync)*(Mt-1.0);
                        Mt = bitwise2(Mt);



                    overA[i]=y;

                    if(OverFactor==4)overA[i]=AiirD_2(y);
                    if(OverFactor==8)overA[i]=AiirD_4(y);
                    if(OverFactor==16)overA[i]=AiirD_8(y);
                    }
                overB[j]=BiirD_2(overA[1]);
                }

                double out = overB[1];
                yp6 = out + Lfp6 * ( yp6 - out );// LP
                yp6b = yp6 + fp6b * ( yp6b - yp6 );//HP
                *audioOut = float(test3*(yp6-(yp6b*hp)));

                msync=*syncIn;

			++pitch;
			++pulseWidth;
			++phaseMod;
			++syncIn;
			++syncPitch;
			++audioOut;
		}
}
void subProcessPulseEco(int sampleFrames)
{
 		auto pitch = getBuffer(pinPitch);
		auto pulseWidth = getBuffer(pinPulseWidth);
		auto phaseMod = getBuffer(pinPhaseMod);
		auto syncIn = getBuffer(pinSyncIn);
		auto syncPitch = getBuffer(pinSyncPitch);
		auto audioOut = getBuffer(pinAudioOut);
		auto level = getBuffer(pinPwLevel);

		for (int sf = sampleFrames; sf > 0; --sf)
		{

                if (*pitch != prev_tuning && *pitch>=-1.0f )
                {
                prev_tuning = *pitch;
                float tuning2=*pitch*10.0f;
                if(tuning2>=VoltLimit)tuning2=VoltLimit;//10,10.33,10.5

                vh=4360.0;
                if(tuning2>=0.0f)
                {
                    if(tuning2<knbh_RD10 )
                    {
                    double kw_tune=tuning2/knbh_RD;
                    int ikw=int(kw_tune);
                    vh=4360+ikw*table_size_RD;
                    }
                    else
                    vh=ikwH;
                }

                double fvoltconv=10000.0f+(tuning2*1000.0f);
                int voltconv=int(fvoltconv);
                double fract_voltconv=fvoltconv-double(voltconv);
                FreqInc =volt_tbl[voltconv]+(fract_voltconv*(volt_tbl[voltconv+1]-volt_tbl[voltconv]));
                FreqInc/=OverFactor;
                }

                if (*syncPitch != prev_tuning2 && *syncPitch>=-1.0f && pinSyncMode==1)
                {
                prev_tuning2 = *syncPitch;
                float tuning2=*syncPitch*10.0f;
                if(tuning2>=VoltLimit)tuning2=VoltLimit;

                double fvoltconv=10000.0f+(tuning2*1000.0f);
                int voltconv=int(fvoltconv);
                double fract_voltconv=fvoltconv-double(voltconv);
                FreqIncSync =volt_tbl[voltconv]+(fract_voltconv*(volt_tbl[voltconv+1]-volt_tbl[voltconv]));
                FreqIncSync/=OverFactor;
                }

                double PW=0.5-(-*pulseWidth*0.5);
                if(PW<0.03)PW=0.03;
                if(PW>0.97)PW=0.97;

                double PM=-*phaseMod;
                if(PM<-1.0)PM=-1.0;
                if(PM>1.0)PM=1.0;


                if(pinResetMode==1 || pinResetMode==2)
                {
                    if (msync<=0.0f && *syncIn>0.0f)Mt= t = 0;
                }


                for (int j=1; j<2+1; j++)
                {


                    for (int i=1; i<loopI+1; i++)
                    {

                        //if(pinSyncMode==1 && Mt < FreqIncSync)t = Mt*(FreqInc/FreqIncSync);

                        double Pht=t+PM;
                        //Pht -= bitwiseOrZero(Pht);
                        Pht = warp2(Pht);

                        double s=Pht*size_end+vh;//size_end = 2048, VH is the position in data
                        int ints=int(s);
                        double fracts=s-double(ints);

                        double Pht2=t+PM+PW;
                        //Pht2 -= bitwiseOrZero(Pht2);
                        Pht2 = warp2(Pht2);

                        double s2=Pht2*size_end+vh;//size_end = 2048, VH is the position in data
                        int ints2=int(s2);
                        double fracts2=s2-double(ints2);

                        double y1 = wav_tbl2[ints]+(fracts*(wav_tbl2[ints+1]-wav_tbl2[ints]));
                        double y2 = wav_tbl2[ints2]+(fracts2*(wav_tbl2[ints2+1]-wav_tbl2[ints2]));
                        double y =((-y2-y1)*0.5)+y1;

                        t += FreqInc;
                        t = bitwise2(t);

                        Mt += FreqIncSync;
                        if (Mt>=1.0 && pinSyncMode==1)t=(FreqInc/FreqIncSync)*(Mt-1.0);
                        Mt = bitwise2(Mt);

                    overA[i]=y;
                    if(OverFactor==4)overA[i]=AiirD_2(y);
                    if(OverFactor==8)overA[i]=AiirD_4(y);
                    if(OverFactor==16)overA[i]=AiirD_8(y);
                    }
                overB[j]=BiirD_2(overA[1]);
                }

                double out = overB[1];
                yp6 = out + Lfp6 * ( yp6 - out );// LP
                yp6b = yp6 + fp6b * ( yp6b - yp6 );//HP
                *audioOut = float(*level*test2*(yp6-(yp6b*hpPw))+(PwDc*(-PW+0.5)));

                msync=*syncIn;

			++pitch;
			++pulseWidth;
			++phaseMod;
			++syncIn;
			++syncPitch;
			++audioOut;
            ++level;
		}
}
void subProcessW2W3Eco(int sampleFrames)
{
 		auto pitch = getBuffer(pinPitch);
		auto pulseWidth = getBuffer(pinPulseWidth);
		auto phaseMod = getBuffer(pinPhaseMod);
		auto syncIn = getBuffer(pinSyncIn);
		auto syncPitch = getBuffer(pinSyncPitch);
		auto audioOut = getBuffer(pinAudioOut);

		for (int sf = sampleFrames; sf > 0; --sf)
		{

                if (*pitch != prev_tuning && *pitch>=-1.0f )
                {
                prev_tuning = *pitch;
                float tuning2=*pitch*10.0f;
                if(tuning2>=VoltLimit)tuning2=VoltLimit;//10,10.33,10.5

                vh=4360.0;
                if(tuning2>=0.0f)
                {
                    if(tuning2<knbh_RD10 )
                    {
                    double kw_tune=tuning2/knbh_RD;
                    int ikw=int(kw_tune);
                    vh=4360+ikw*table_size_RD;
                    }
                    else
                    vh=ikwH;
                }

                double fvoltconv=10000.0f+(tuning2*1000.0f);
                int voltconv=int(fvoltconv);
                double fract_voltconv=fvoltconv-double(voltconv);
                FreqInc =volt_tbl[voltconv]+(fract_voltconv*(volt_tbl[voltconv+1]-volt_tbl[voltconv]));
                FreqInc/=OverFactor;
                }

                if (*syncPitch != prev_tuning2 && *syncPitch>=-1.0f && pinSyncMode==1)
                {
                prev_tuning2 = *syncPitch;
                float tuning2=*syncPitch*10.0f;
                if(tuning2>=VoltLimit)tuning2=VoltLimit;

                double fvoltconv=10000.0f+(tuning2*1000.0f);
                int voltconv=int(fvoltconv);
                double fract_voltconv=fvoltconv-double(voltconv);
                FreqIncSync =volt_tbl[voltconv]+(fract_voltconv*(volt_tbl[voltconv+1]-volt_tbl[voltconv]));
                FreqIncSync/=OverFactor;
                }

                double Mix=*pulseWidth;
                if(Mix<-1.0)Mix=-1.0;
                if(Mix>1.0)Mix=1.0;

                double PM=-*phaseMod;
                if(PM<-1.0)PM=-1.0;
                if(PM>1.0)PM=1.0;


                if(pinResetMode==1 || pinResetMode==2)
                {
                    if (msync<=0.0f && *syncIn>0.0f)Mt= t = 0;
                }


                for (int j=1; j<2+1; j++)
                {


                    for (int i=1; i<loopI+1; i++)
                    {


                        //if(pinSyncMode==1 && Mt < FreqIncSync)t = Mt*(FreqInc/FreqIncSync);


                        double Pht=t+PM;
                        //Pht -= bitwiseOrZero(Pht);
                        Pht = warp2(Pht);

                        double s=Pht*size_end+vh;//size_end = 2048, VH is the position in data
                        int ints=int(s);
                        double fracts=s-double(ints);

                        double y1 = wav_tbl2[ints]+(fracts*(wav_tbl2[ints+1]-wav_tbl2[ints]));
                        double y2 = wav_tbl3[ints]+(fracts*(wav_tbl3[ints+1]-wav_tbl3[ints]));
                        double y =((y2-y1)*Mix)+y1;

                        t += FreqInc;
                        t = bitwise2(t);

                        Mt += FreqIncSync;
                        if (Mt>=1.0 && pinSyncMode==1)t=(FreqInc/FreqIncSync)*(Mt-1.0);
                        Mt = bitwise2(Mt);

                    overA[i]=y;
                    if(OverFactor==4)overA[i]=AiirD_2(y);
                    if(OverFactor==8)overA[i]=AiirD_4(y);
                    if(OverFactor==16)overA[i]=AiirD_8(y);
                    }
                overB[j]=BiirD_2(overA[1]);
                }

                double out = overB[1];
                yp6 = out + Lfp6 * ( yp6 - out );// LP
                yp6b = yp6 + fp6b * ( yp6b - yp6 );//HP
                *audioOut = float(test3*test2*(yp6-(yp6b*hp)));

                msync=*syncIn;

			++pitch;
			++pulseWidth;
			++phaseMod;
			++syncIn;
			++syncPitch;
			++audioOut;
		}
}
void subProcessSineSyncExtEco(int sampleFrames)
{
		auto pitch = getBuffer(pinPitch);
		auto pulseWidth = getBuffer(pinPulseWidth);
		auto phaseMod = getBuffer(pinPhaseMod);
		auto syncIn = getBuffer(pinSyncIn);
		auto syncPitch = getBuffer(pinSyncPitch);
		auto audioOut = getBuffer(pinAudioOut);

		for (int sf = sampleFrames; sf > 0; --sf)
		{


                if (*pitch != prev_tuning && *pitch>=-1.0f )
                {
                prev_tuning = *pitch;
                float tuning2=*pitch*10.0f;
                if(tuning2>=VoltLimit)tuning2=VoltLimit;

                    vh=4360.0;
                    if(tuning2>=0.0f)
                    {
                        if(tuning2<knbh_RD10 )
                        {
                        double kw_tune=tuning2/knbh_RD;
                        int ikw=int(kw_tune);
                        vh=4360+ikw*table_size_RD;
                        }
                        else
                        vh=ikwH;
                    }

                double fvoltconv=10000.0f+(tuning2*1000.0f);
                int voltconv=int(fvoltconv);
                double fract_voltconv=fvoltconv-double(voltconv);
                FreqInc =volt_tbl[voltconv]+(fract_voltconv*(volt_tbl[voltconv+1]-volt_tbl[voltconv]));
                FreqInc/=OverFactor;
                }

                double PM=-*phaseMod;
                if(PM<-1.0)PM=-1.0;
                if(PM>1.0)PM=1.0;

                //(*syncIn - delay_inJ)/2;
                // It's to calculate the value between current slp (*in) and N-1 spl (delay_in) and this one is divised by sample factor.
                //Just to avoid the Up filter works on same values because it's IIR filter
                yS = *syncIn + SLp * ( yS - *syncIn );// fixed 440hz (SLp) -6 dB Low pass to avoid peaks on synchro signal, better results!
                yS2 = yS + SLp * ( yS2 - yS );// -12 dB...
                double SyncJ=(yS2 - delay_inJ)/2;

                for (int j=1; j<2+1; j++)
                {

                double upJ=(SyncJ*j)+delay_inJ;//increment the sample in value with each part of (spl-spl N-1)
                UoverB[j]=BiirU_2(upJ);// set the spl in IIR filter buffer

                    double SyncI=(UoverB[1] - delay_inI)/OverFactor/2;
                    for (int i=1; i<loopI+1; i++)
                    {

                        double upI=(SyncI*i)+delay_inI;
                        UoverA[i]=upI;
                        if(OverFactor==4)UoverA[i]=AiirU_2(upI);
                        if(OverFactor==8)UoverA[i]=AiirU_4(upI);
                        if(OverFactor==16)UoverA[i]=AiirU_8(upI);

                        //if (msync<0.0f && UoverA[i]>=0.0)t = 0;
                        double syncPrevious = msync;
                        double syncCurrent = UoverA[i];
                        if (syncPrevious < 0.0 && syncCurrent >= 0.0 && yS2 > 0.0)
                        {
                            double difference = (syncCurrent - syncPrevious);
                            double crossing = std::fmax(0.0,std::fmin(1.0,-syncPrevious / difference));
                            t = FreqInc * (1.0 - crossing);
                            t = bitwise2(t);
                        }
                        msync = syncCurrent;

                        double Pht=t+PM;
                        //Pht -= bitwiseOrZero(Pht);
                        Pht = warp2(Pht);

                        double s=Pht*size_end+vh;//size_end = 2048, VH is the position in data
                        int ints=int(s);
                        double fracts=s-double(ints);

                        double y = wav_tbl[ints]+(fracts*(wav_tbl[ints+1]-wav_tbl[ints]));

                        t += FreqInc;
                        t = bitwise2(t);

                        overA[i]=y;

                        if(OverFactor==4)overA[i]=AiirD_2(y);
                        if(OverFactor==8)overA[i]=AiirD_4(y);
                        if(OverFactor==16)overA[i]=AiirD_8(y);
                    }
                overB[j]=BiirD_2(overA[1]);
                delay_inI=UoverB[1];//spl N-1
                }

                double out = overB[1];
                yp6 = out + Lfp6 * ( yp6 - out );// LP
                yp6b = yp6 + fp6b * ( yp6b - yp6 );//HP
                *audioOut = float(test*(yp6-(yp6b*hp)));

                delay_inJ=yS2;//spl N-1

			++pitch;
			++pulseWidth;
			++phaseMod;
			++syncIn;
			++syncPitch;
			++audioOut;
		}
}
void subProcessRampSyncExtEco(int sampleFrames)
{
		auto pitch = getBuffer(pinPitch);
		auto pulseWidth = getBuffer(pinPulseWidth);
		auto phaseMod = getBuffer(pinPhaseMod);
		auto syncIn = getBuffer(pinSyncIn);
		auto syncPitch = getBuffer(pinSyncPitch);
		auto audioOut = getBuffer(pinAudioOut);

		for (int sf = sampleFrames; sf > 0; --sf)
		{


                if (*pitch != prev_tuning && *pitch>=-1.0f )
                {
                prev_tuning = *pitch;
                float tuning2=*pitch*10.0f;
                if(tuning2>=VoltLimit)tuning2=VoltLimit;

                    vh=4360.0;
                    if(tuning2>=0.0f)
                    {
                        if(tuning2<knbh_RD10 )
                        {
                        double kw_tune=tuning2/knbh_RD;
                        int ikw=int(kw_tune);
                        vh=4360+ikw*table_size_RD;
                        }
                        else
                        vh=ikwH;
                    }

                double fvoltconv=10000.0f+(tuning2*1000.0f);
                int voltconv=int(fvoltconv);
                double fract_voltconv=fvoltconv-double(voltconv);
                FreqInc =volt_tbl[voltconv]+(fract_voltconv*(volt_tbl[voltconv+1]-volt_tbl[voltconv]));
                FreqInc/=OverFactor;
                }

                double PM=-*phaseMod;
                if(PM<-1.0)PM=-1.0;
                if(PM>1.0)PM=1.0;

                //(*syncIn - delay_inJ)/2;
                // It's to calculate the value between current slp (*in) and N-1 spl (delay_in) and this one is divised by sample factor.
                //Just to avoid the Up filter works on same values because it's IIR filter
                yS = *syncIn + SLp * ( yS - *syncIn );// fixed 440hz (SLp) -6 dB Low pass to avoid peaks on synchro signal, better results!
                yS2 = yS + SLp * ( yS2 - yS );// -12 dB...
                double SyncJ=(yS2 - delay_inJ)/2;

                for (int j=1; j<2+1; j++)
                {

                double upJ=(SyncJ*j)+delay_inJ;//increment the sample in value with each part of (spl-spl N-1)
                UoverB[j]=BiirU_2(upJ);// set the spl in IIR filter buffer

                    double SyncI=(UoverB[1] - delay_inI)/OverFactor/2;
                    for (int i=1; i<loopI+1; i++)
                    {

                        double upI=(SyncI*i)+delay_inI;
                        UoverA[i]=upI;
                        if(OverFactor==4)UoverA[i]=AiirU_2(upI);
                        if(OverFactor==8)UoverA[i]=AiirU_4(upI);
                        if(OverFactor==16)UoverA[i]=AiirU_8(upI);

                        //if (msync<0.0f && UoverA[i]>=0.0)t = 0;
                        double syncPrevious = msync;
                        double syncCurrent = UoverA[i];
                        if (syncPrevious < 0.0 && syncCurrent >= 0.0 && yS2 > 0.0)
                        {
                            double difference = (syncCurrent - syncPrevious);
                            double crossing = std::fmax(0.0,std::fmin(1.0,-syncPrevious / difference));
                            t = FreqInc * (1.0 - crossing);
                            t = bitwise2(t);
                        }
                        msync = syncCurrent;

                        double Pht=t+PM;
                        //Pht -= bitwiseOrZero(Pht);
                        Pht = warp2(Pht);

                        double s=Pht*size_end+vh;//size_end = 2048, VH is the position in data
                        int ints=int(s);
                        double fracts=s-double(ints);

                        double y = wav_tbl2[ints]+(fracts*(wav_tbl2[ints+1]-wav_tbl2[ints]));

                        t += FreqInc;
                        t = bitwise2(t);

                        overA[i]=y;

                        if(OverFactor==4)overA[i]=AiirD_2(y);
                        if(OverFactor==8)overA[i]=AiirD_4(y);
                        if(OverFactor==16)overA[i]=AiirD_8(y);
                    }
                overB[j]=BiirD_2(overA[1]);
                delay_inI=UoverB[1];//spl N-1
                }

                double out = overB[1];
                yp6 = out + Lfp6 * ( yp6 - out );// LP
                yp6b = yp6 + fp6b * ( yp6b - yp6 );//HP
                *audioOut = float(test2*(yp6-(yp6b*hp)));

                delay_inJ=yS2;//spl N-1

			++pitch;
			++pulseWidth;
			++phaseMod;
			++syncIn;
			++syncPitch;
			++audioOut;
		}
}
void subProcessSawSyncExtEco(int sampleFrames)
{
		auto pitch = getBuffer(pinPitch);
		auto pulseWidth = getBuffer(pinPulseWidth);
		auto phaseMod = getBuffer(pinPhaseMod);
		auto syncIn = getBuffer(pinSyncIn);
		auto syncPitch = getBuffer(pinSyncPitch);
		auto audioOut = getBuffer(pinAudioOut);

		for (int sf = sampleFrames; sf > 0; --sf)
		{


                if (*pitch != prev_tuning && *pitch>=-1.0f )
                {
                prev_tuning = *pitch;
                float tuning2=*pitch*10.0f;
                if(tuning2>=VoltLimit)tuning2=VoltLimit;

                    vh=4360.0;
                    if(tuning2>=0.0f)
                    {
                        if(tuning2<knbh_RD10 )
                        {
                        double kw_tune=tuning2/knbh_RD;
                        int ikw=int(kw_tune);
                        vh=4360+ikw*table_size_RD;
                        }
                        else
                        vh=ikwH;
                    }

                double fvoltconv=10000.0f+(tuning2*1000.0f);
                int voltconv=int(fvoltconv);
                double fract_voltconv=fvoltconv-double(voltconv);
                FreqInc =volt_tbl[voltconv]+(fract_voltconv*(volt_tbl[voltconv+1]-volt_tbl[voltconv]));
                FreqInc/=OverFactor;
                }

                double PM=-*phaseMod;
                if(PM<-1.0)PM=-1.0;
                if(PM>1.0)PM=1.0;

                //(*syncIn - delay_inJ)/2;
                // It's to calculate the value between current slp (*in) and N-1 spl (delay_in) and this one is divised by sample factor.
                //Just to avoid the Up filter works on same values because it's IIR filter
                yS = *syncIn + SLp * ( yS - *syncIn );// fixed 440hz (SLp) -6 dB Low pass to avoid peaks on synchro signal, better results!
                yS2 = yS + SLp * ( yS2 - yS );// -12 dB...
                double SyncJ=(yS2 - delay_inJ)/2;

                for (int j=1; j<2+1; j++)
                {

                double upJ=(SyncJ*j)+delay_inJ;//increment the sample in value with each part of (spl-spl N-1)
                UoverB[j]=BiirU_2(upJ);// set the spl in IIR filter buffer

                    double SyncI=(UoverB[1] - delay_inI)/OverFactor/2;
                    for (int i=1; i<loopI+1; i++)
                    {

                        double upI=(SyncI*i)+delay_inI;
                        UoverA[i]=upI;
                        if(OverFactor==4)UoverA[i]=AiirU_2(upI);
                        if(OverFactor==8)UoverA[i]=AiirU_4(upI);
                        if(OverFactor==16)UoverA[i]=AiirU_8(upI);

                        //if (msync<0.0f && UoverA[i]>=0.0)t = 0;
                        double syncPrevious = msync;
                        double syncCurrent = UoverA[i];
                        if (syncPrevious < 0.0 && syncCurrent >= 0.0 && yS2 > 0.0)
                        {
                            double difference = (syncCurrent - syncPrevious);
                            double crossing = std::fmax(0.0,std::fmin(1.0,-syncPrevious / difference));
                            t = FreqInc * (1.0 - crossing);
                            t = bitwise2(t);
                        }
                        msync = syncCurrent;

                        double Pht=t+PM;
                        //Pht -= bitwiseOrZero(Pht);
                        Pht = warp2(Pht);

                        double s=Pht*size_end+vh;//size_end = 2048, VH is the position in data
                        int ints=int(s);
                        double fracts=s-double(ints);

                        double y = wav_tbl2[ints]+(fracts*(wav_tbl2[ints+1]-wav_tbl2[ints]));

                        t += FreqInc;
                        t = bitwise2(t);

                        overA[i]=-y;

                        if(OverFactor==4)overA[i]=AiirD_2(-y);
                        if(OverFactor==8)overA[i]=AiirD_4(-y);
                        if(OverFactor==16)overA[i]=AiirD_8(-y);
                    }
                overB[j]=BiirD_2(overA[1]);
                delay_inI=UoverB[1];//spl N-1
                }

                double out = overB[1];
                yp6 = out + Lfp6 * ( yp6 - out );// LP
                yp6b = yp6 + fp6b * ( yp6b - yp6 );//HP
                *audioOut = float(test2*(yp6-(yp6b*hp)));

                delay_inJ=yS2;//spl N-1

			++pitch;
			++pulseWidth;
			++phaseMod;
			++syncIn;
			++syncPitch;
			++audioOut;
		}
}
void subProcessTriSyncExtEco(int sampleFrames)
{
		auto pitch = getBuffer(pinPitch);
		auto pulseWidth = getBuffer(pinPulseWidth);
		auto phaseMod = getBuffer(pinPhaseMod);
		auto syncIn = getBuffer(pinSyncIn);
		auto syncPitch = getBuffer(pinSyncPitch);
		auto audioOut = getBuffer(pinAudioOut);

		for (int sf = sampleFrames; sf > 0; --sf)
		{


                if (*pitch != prev_tuning && *pitch>=-1.0f )
                {
                prev_tuning = *pitch;
                float tuning2=*pitch*10.0f;
                if(tuning2>=VoltLimit)tuning2=VoltLimit;

                    vh=4360.0;
                    if(tuning2>=0.0f)
                    {
                        if(tuning2<knbh_RD10 )
                        {
                        double kw_tune=tuning2/knbh_RD;
                        int ikw=int(kw_tune);
                        vh=4360+ikw*table_size_RD;
                        }
                        else
                        vh=ikwH;
                    }

                double fvoltconv=10000.0f+(tuning2*1000.0f);
                int voltconv=int(fvoltconv);
                double fract_voltconv=fvoltconv-double(voltconv);
                FreqInc =volt_tbl[voltconv]+(fract_voltconv*(volt_tbl[voltconv+1]-volt_tbl[voltconv]));
                FreqInc/=OverFactor;
                }

                double PM=-*phaseMod;
                if(PM<-1.0)PM=-1.0;
                if(PM>1.0)PM=1.0;

                //(*syncIn - delay_inJ)/2;
                // It's to calculate the value between current slp (*in) and N-1 spl (delay_in) and this one is divised by sample factor.
                //Just to avoid the Up filter works on same values because it's IIR filter
                yS = *syncIn + SLp * ( yS - *syncIn );// fixed 440hz (SLp) -6 dB Low pass to avoid peaks on synchro signal, better results!
                yS2 = yS + SLp * ( yS2 - yS );// -12 dB...
                double SyncJ=(yS2 - delay_inJ)/2;

                for (int j=1; j<2+1; j++)
                {

                double upJ=(SyncJ*j)+delay_inJ;//increment the sample in value with each part of (spl-spl N-1)
                UoverB[j]=BiirU_2(upJ);// set the spl in IIR filter buffer

                    double SyncI=(UoverB[1] - delay_inI)/OverFactor/2;
                    for (int i=1; i<loopI+1; i++)
                    {

                        double upI=(SyncI*i)+delay_inI;
                        UoverA[i]=upI;
                        if(OverFactor==4)UoverA[i]=AiirU_2(upI);
                        if(OverFactor==8)UoverA[i]=AiirU_4(upI);
                        if(OverFactor==16)UoverA[i]=AiirU_8(upI);

                        //if (msync<0.0f && UoverA[i]>=0.0)t = 0;
                        double syncPrevious = msync;
                        double syncCurrent = UoverA[i];
                        if (syncPrevious < 0.0 && syncCurrent >= 0.0 && yS2 > 0.0)
                        {
                            double difference = (syncCurrent - syncPrevious);
                            double crossing = std::fmax(0.0,std::fmin(1.0,-syncPrevious / difference));
                            t = FreqInc * (1.0 - crossing);
                            t = bitwise2(t);
                        }
                        msync = syncCurrent;

                        double Pht=t+PM;
                        //Pht -= bitwiseOrZero(Pht);
                        Pht = warp2(Pht);

                        double s=Pht*size_end+vh;//size_end = 2048, VH is the position in data
                        int ints=int(s);
                        double fracts=s-double(ints);

                        double y = wav_tbl3[ints]+(fracts*(wav_tbl3[ints+1]-wav_tbl3[ints]));

                        t += FreqInc;
                        t = bitwise2(t);

                        overA[i]=y;

                        if(OverFactor==4)overA[i]=AiirD_2(y);
                        if(OverFactor==8)overA[i]=AiirD_4(y);
                        if(OverFactor==16)overA[i]=AiirD_8(y);
                    }
                overB[j]=BiirD_2(overA[1]);
                delay_inI=UoverB[1];//spl N-1
                }

                double out = overB[1];
                yp6 = out + Lfp6 * ( yp6 - out );// LP
                yp6b = yp6 + fp6b * ( yp6b - yp6 );//HP
                *audioOut = float(test3*(yp6-(yp6b*hp)));

                delay_inJ=yS2;//spl N-1

			++pitch;
			++pulseWidth;
			++phaseMod;
			++syncIn;
			++syncPitch;
			++audioOut;
		}
}
void subProcessPulseSyncExtEco(int sampleFrames)
{
		auto pitch = getBuffer(pinPitch);
		auto pulseWidth = getBuffer(pinPulseWidth);
		auto phaseMod = getBuffer(pinPhaseMod);
		auto syncIn = getBuffer(pinSyncIn);
		auto syncPitch = getBuffer(pinSyncPitch);
		auto audioOut = getBuffer(pinAudioOut);
		auto level = getBuffer(pinPwLevel);

		for (int sf = sampleFrames; sf > 0; --sf)
		{


                if (*pitch != prev_tuning && *pitch>=-1.0f )
                {
                prev_tuning = *pitch;
                float tuning2=*pitch*10.0f;
                if(tuning2>=VoltLimit)tuning2=VoltLimit;

                    vh=4360.0;
                    if(tuning2>=0.0f)
                    {
                        if(tuning2<knbh_RD10 )
                        {
                        double kw_tune=tuning2/knbh_RD;
                        int ikw=int(kw_tune);
                        vh=4360+ikw*table_size_RD;
                        }
                        else
                        vh=ikwH;
                    }

                double fvoltconv=10000.0f+(tuning2*1000.0f);
                int voltconv=int(fvoltconv);
                double fract_voltconv=fvoltconv-double(voltconv);
                FreqInc =volt_tbl[voltconv]+(fract_voltconv*(volt_tbl[voltconv+1]-volt_tbl[voltconv]));
                FreqInc/=OverFactor;
                }

                double PW=0.5-(-*pulseWidth*0.5);
                if(PW<0.03)PW=0.03;
                if(PW>0.97)PW=0.97;

                double PM=-*phaseMod;
                if(PM<-1.0)PM=-1.0;
                if(PM>1.0)PM=1.0;

                //float PM=-(*phaseMod*0.5f);
                //if(PM<-0.5f)PM=-0.5f;
                //if(PM>0.5f)PM=0.5f;

                //float PM=(-*phaseMod+1.0f)*0.5f;
                //if(PM<0.0f)PM=0.0f;
                //if(PM>1.0f)PM=1.0f;

                //(*syncIn - delay_inJ)/2;
                // It's to calculate the value between current slp (*in) and N-1 spl (delay_in) and this one is divised by sample factor.
                //Just to avoid the Up filter works on same values because it's IIR filter
                yS = *syncIn + SLp * ( yS - *syncIn );// fixed 440hz (SLp) -6 dB Low pass to avoid peaks on synchro signal, better results!
                yS2 = yS + SLp * ( yS2 - yS );// -12 dB...
                double SyncJ=(yS2 - delay_inJ)/2;

                for (int j=1; j<2+1; j++)
                {

                double upJ=(SyncJ*j)+delay_inJ;//increment the sample in value with each part of (spl-spl N-1)
                UoverB[j]=BiirU_2(upJ);// set the spl in IIR filter buffer

                    double SyncI=(UoverB[1] - delay_inI)/OverFactor/2;
                    for (int i=1; i<loopI+1; i++)
                    {

                        double upI=(SyncI*i)+delay_inI;
                        UoverA[i]=upI;
                        if(OverFactor==4)UoverA[i]=AiirU_2(upI);
                        if(OverFactor==8)UoverA[i]=AiirU_4(upI);
                        if(OverFactor==16)UoverA[i]=AiirU_8(upI);

                        //if (msync<0.0f && UoverA[i]>=0.0)t = 0;
                        double syncPrevious = msync;
                        double syncCurrent = UoverA[i];
                        if (syncPrevious < 0.0 && syncCurrent >= 0.0 && yS2 > 0.0)
                        {
                            double difference = (syncCurrent - syncPrevious);
                            double crossing = std::fmax(0.0,std::fmin(1.0,-syncPrevious / difference));
                            t = FreqInc * (1.0 - crossing);
                            t = bitwise2(t);
                        }
                        msync = syncCurrent;

                        double Pht=t+PM;
                        //Pht -= bitwiseOrZero(Pht);
                        Pht = warp2(Pht);

                        double s=Pht*size_end+vh;//size_end = 2048, VH is the position in data
                        int ints=int(s);
                        double fracts=s-double(ints);

                        double Pht2=t+PM+PW;
                        //Pht2 -= bitwiseOrZero(Pht2);
                        Pht2 = warp2(Pht2);

                        double s2=Pht2*size_end+vh;//size_end = 2048, VH is the position in data
                        int ints2=int(s2);
                        double fracts2=s2-double(ints2);

                        double y1 = wav_tbl2[ints]+(fracts*(wav_tbl2[ints+1]-wav_tbl2[ints]));
                        double y2 = wav_tbl2[ints2]+(fracts2*(wav_tbl2[ints2+1]-wav_tbl2[ints2]));
                        double y =((-y2-y1)*0.5)+y1;

                        t += FreqInc;
                        t = bitwise2(t);

                        overA[i]=y;

                        if(OverFactor==4)overA[i]=AiirD_2(y);
                        if(OverFactor==8)overA[i]=AiirD_4(y);
                        if(OverFactor==16)overA[i]=AiirD_8(y);
                    }
                overB[j]=BiirD_2(overA[1]);
                delay_inI=UoverB[1];//spl N-1
                }

                double out = overB[1];
                yp6 = out + Lfp6 * ( yp6 - out );// LP
                yp6b = yp6 + fp6b * ( yp6b - yp6 );//HP
                //*audioOut = float(*level*test2*(yp6-(yp6b*hpPw)-PW+0.5));
                *audioOut = float(*level*test2*(yp6-(yp6b*hpPw))+(PwDc*(-PW+0.5)));



                delay_inJ=yS2;//spl N-1

			++pitch;
			++pulseWidth;
			++phaseMod;
			++syncIn;
			++syncPitch;
			++audioOut;
			++level;
		}
}
void subProcessW2W3SyncExtEco(int sampleFrames)
{
		auto pitch = getBuffer(pinPitch);
		auto pulseWidth = getBuffer(pinPulseWidth);
		auto phaseMod = getBuffer(pinPhaseMod);
		auto syncIn = getBuffer(pinSyncIn);
		auto syncPitch = getBuffer(pinSyncPitch);
		auto audioOut = getBuffer(pinAudioOut);

		for (int sf = sampleFrames; sf > 0; --sf)
		{


                if (*pitch != prev_tuning && *pitch>=-1.0f )
                {
                prev_tuning = *pitch;
                float tuning2=*pitch*10.0f;
                if(tuning2>=VoltLimit)tuning2=VoltLimit;

                    vh=4360.0;
                    if(tuning2>=0.0f)
                    {
                        if(tuning2<knbh_RD10 )
                        {
                        double kw_tune=tuning2/knbh_RD;
                        int ikw=int(kw_tune);
                        vh=4360+ikw*table_size_RD;
                        }
                        else
                        vh=ikwH;
                    }

                double fvoltconv=10000.0f+(tuning2*1000.0f);
                int voltconv=int(fvoltconv);
                double fract_voltconv=fvoltconv-double(voltconv);
                FreqInc =volt_tbl[voltconv]+(fract_voltconv*(volt_tbl[voltconv+1]-volt_tbl[voltconv]));
                FreqInc/=OverFactor;
                }

                double Mix=*pulseWidth;
                if(Mix<-1.0)Mix=-1.0;
                if(Mix>1.0)Mix=1.0;

                double PM=-*phaseMod;
                if(PM<-1.0)PM=-1.0;
                if(PM>1.0)PM=1.0;

                //float PM=-(*phaseMod*0.5f);
                //if(PM<-0.5f)PM=-0.5f;
                //if(PM>0.5f)PM=0.5f;

                //float PM=(-*phaseMod+1.0f)*0.5f;
                //if(PM<0.0f)PM=0.0f;
                //if(PM>1.0f)PM=1.0f;

                //(*syncIn - delay_inJ)/2;
                // It's to calculate the value between current slp (*in) and N-1 spl (delay_in) and this one is divised by sample factor.
                //Just to avoid the Up filter works on same values because it's IIR filter
                yS = *syncIn + SLp * ( yS - *syncIn );// fixed 440hz (SLp) -6 dB Low pass to avoid peaks on synchro signal, better results!
                yS2 = yS + SLp * ( yS2 - yS );// -12 dB...
                double SyncJ=(yS2 - delay_inJ)/2;

                for (int j=1; j<2+1; j++)
                {

                double upJ=(SyncJ*j)+delay_inJ;//increment the sample in value with each part of (spl-spl N-1)
                UoverB[j]=BiirU_2(upJ);// set the spl in IIR filter buffer

                    double SyncI=(UoverB[1] - delay_inI)/OverFactor/2;
                    for (int i=1; i<loopI+1; i++)
                    {

                        double upI=(SyncI*i)+delay_inI;
                        UoverA[i]=upI;
                        if(OverFactor==4)UoverA[i]=AiirU_2(upI);
                        if(OverFactor==8)UoverA[i]=AiirU_4(upI);
                        if(OverFactor==16)UoverA[i]=AiirU_8(upI);

                        //if (msync<0.0f && UoverA[i]>=0.0)t = 0;
                        double syncPrevious = msync;
                        double syncCurrent = UoverA[i];
                        if (syncPrevious < 0.0 && syncCurrent >= 0.0 && yS2 > 0.0)
                        {
                            double difference = (syncCurrent - syncPrevious);
                            double crossing = std::fmax(0.0,std::fmin(1.0,-syncPrevious / difference));
                            t = FreqInc * (1.0 - crossing);
                            t = bitwise2(t);
                        }
                        msync = syncCurrent;

                        double Pht=t+PM;
                        //Pht -= bitwiseOrZero(Pht);
                        Pht = warp2(Pht);

                        double s=Pht*size_end+vh;//size_end = 2048, VH is the position in data
                        int ints=int(s);
                        double fracts=s-double(ints);

                        double y1 = wav_tbl2[ints]+(fracts*(wav_tbl2[ints+1]-wav_tbl2[ints]));
                        double y2 = wav_tbl3[ints]+(fracts*(wav_tbl3[ints+1]-wav_tbl3[ints]));
                        double y =((y2-y1)*Mix)+y1;

                        t += FreqInc;
                        t = bitwise2(t);

                        overA[i]=y;

                        if(OverFactor==4)overA[i]=AiirD_2(y);
                        if(OverFactor==8)overA[i]=AiirD_4(y);
                        if(OverFactor==16)overA[i]=AiirD_8(y);
                    }
                overB[j]=BiirD_2(overA[1]);
                delay_inI=UoverB[1];//spl N-1
                }

                double out = overB[1];
                yp6 = out + Lfp6 * ( yp6 - out );// LP
                yp6b = yp6 + fp6b * ( yp6b - yp6 );//HP
                *audioOut = float(test3*test2*(yp6-(yp6b*hp)));

                delay_inJ=yS2;//spl N-1

			++pitch;
			++pulseWidth;
			++phaseMod;
			++syncIn;
			++syncPitch;
			++audioOut;
		}
}
void subProcessWhiteNoise( int sampleFrames )
{
    auto audioOut = getBuffer(pinAudioOut);

	unsigned int itemp;
	unsigned int idum = random;
	const unsigned int jflone = 0x3f800000; // see 'numerical recipies in c' pg 285
	const unsigned int jflmsk = 0x007fffff;

	for( int s = sampleFrames; s > 0; --s )
	{
		idum = idum * 1664525L + 1013904223L;// use mask to quickly convert integer to float between -0.5 and 0.5
		itemp = jflone | (jflmsk & idum);
		*audioOut++ = (*(float*)&itemp) - 1.5f;
	}

	random = idum; // store new random number
}
void subProcessPinkNoise( int sampleFrames )
{
    auto audioOut = getBuffer(pinAudioOut);

	unsigned int itemp;
	unsigned int idum = random;
	const unsigned int jflone = 0x3f800000; // see 'numerical recipies in c' pg 285
	const unsigned int jflmsk = 0x007fffff;

	for( int s = sampleFrames; s > 0; --s )
	{
		idum = idum * 1664525L + 1013904223L;
		// use mask to quickly convert integer to float between -0.5 and 0.5
		itemp = jflone | (jflmsk & idum);
		float white = (*(float*)&itemp) - 1.5f;

		// filtering white noise.
		buf0 = 0.997f * buf0 + 0.029591f * white;
		buf1 = 0.985f * buf1 + 0.032534f * white;
		buf2 = 0.950f * buf2 + 0.048056f * white;
		buf3 = 0.850f * buf3 + 0.090579f * white;
		buf4 = 0.620f * buf4 + 0.108990f * white;
		buf5 = 0.250f * buf5 + 0.255784f * white;
		*audioOut++ = buf0 + buf1 + buf2 + buf3 + buf4 + buf5;
	}

	random = idum; // store new random number
}
double AiirD_8(double NewSample)
{
    int n;
    //shift the old samples
    for(n=NCoef; n>0; n--)
    {
       AxD8[n] = AxD8[n-1];
       AyD8[n] = AyD8[n-1];
    }

    //Calculate the new output
    AxD8[0] = NewSample;
    AyD8[0] = ACoef8[0] * AxD8[0];

    for(n=1; n<=NCoef; n++)AyD8[0] += ACoef8[n] * AxD8[n] - BCoef8[n] * AyD8[n];

    return AyD8[0];
}
double AiirD_4(double NewSample)
{
    int n;
    //shift the old samples
    for(n=NCoef; n>0; n--)
    {
       AxD4[n] = AxD4[n-1];
       AyD4[n] = AyD4[n-1];
    }

    //Calculate the new output
    AxD4[0] = NewSample;
    AyD4[0] = ACoef4[0] * AxD4[0];

    for(n=1; n<=NCoef; n++)AyD4[0] += ACoef4[n] * AxD4[n] - BCoef4[n] * AyD4[n];

    return AyD4[0];
}
double AiirD_2(double NewSample)
{
    int n;
    //shift the old samples
    for(n=NCoef; n>0; n--)
    {
       AxD2[n] = AxD2[n-1];
       AyD2[n] = AyD2[n-1];
    }

    //Calculate the new output
    AxD2[0] = NewSample;
    AyD2[0] = ACoef2[0] * AxD2[0];

    for(n=1; n<=NCoef; n++)AyD2[0] += ACoef2[n] * AxD2[n] - BCoef2[n] * AyD2[n];

    return AyD2[0];
    //return AyD2[0];
}
double BiirD_8(double NewSample)
{
    int n;
    //shift the old samples
    for(n=NCoef; n>0; n--)
    {
       BxD8[n] = BxD8[n-1];
       ByD8[n] = ByD8[n-1];
    }

    //Calculate the new output
    BxD8[0] = NewSample;
    ByD8[0] = ACoef8[0] * BxD8[0];

    for(n=1; n<=NCoef; n++)ByD8[0] += ACoef8[n] * BxD8[n] - BCoef8[n] * ByD8[n];

    return ByD8[0];
}
double BiirD_4(double NewSample)
{
    int n;
    //shift the old samples
    for(n=NCoef; n>0; n--)
    {
       BxD4[n] = BxD4[n-1];
       ByD4[n] = ByD4[n-1];
    }

    //Calculate the new output
    BxD4[0] = NewSample;
    ByD4[0] = ACoef4[0] * BxD4[0];

    for(n=1; n<=NCoef; n++)ByD4[0] += ACoef4[n] * BxD4[n] - BCoef4[n] * ByD4[n];

    return ByD4[0];
}
double BiirD_2(double NewSample)
{
    int n;
    //shift the old samples
    for(n=NCoef; n>0; n--)
    {
       BxD2[n] = BxD2[n-1];
       ByD2[n] = ByD2[n-1];
    }

    //Calculate the new output
    BxD2[0] = NewSample;
    ByD2[0] = ACoef2[0] * BxD2[0];

    for(n=1; n<=NCoef; n++)ByD2[0] += ACoef2[n] * BxD2[n] - BCoef2[n] * ByD2[n];

    return ByD2[0];
    //return AyD2[0];
}
double AiirU_8(double NewSample)
{
    int n;
    //shift the old samples
    for(n=NCoef; n>0; n--)
    {
       AxU8[n] = AxU8[n-1];
       AyU8[n] = AyU8[n-1];
    }

    //Calculate the new output
    AxU8[0] = NewSample;
    AyU8[0] = ACoef8[0] * AxU8[0];

    for(n=1; n<=NCoef; n++)AyU8[0] += ACoef8[n] * AxU8[n] - BCoef8[n] * AyU8[n];

    return AyU8[0];
}
double AiirU_4(double NewSample)
{
    int n;
    //shift the old samples
    for(n=NCoef; n>0; n--)
    {
       AxU4[n] = AxU4[n-1];
       AyU4[n] = AyU4[n-1];
    }

    //Calculate the new output
    AxU4[0] = NewSample;
    AyU4[0] = ACoef4[0] * AxU4[0];

    for(n=1; n<=NCoef; n++)AyU4[0] += ACoef4[n] * AxU4[n] - BCoef4[n] * AyU4[n];

    return AyU4[0];
}
double AiirU_2(double NewSample)
{
    int n;
    //shift the old samples
    for(n=NCoef; n>0; n--)
    {
       AxU2[n] = AxU2[n-1];
       AyU2[n] = AyU2[n-1];
    }

    //Calculate the new output
    AxU2[0] = NewSample;
    AyU2[0] = ACoef2[0] * AxU2[0];

    for(n=1; n<=NCoef; n++)AyU2[0] += ACoef2[n] * AxU2[n] - BCoef2[n] * AyU2[n];

    return AyU2[0];
    //return AyU2[0];
}
double BiirU_8(double NewSample)
{
    int n;
    //shift the old samples
    for(n=NCoef; n>0; n--)
    {
       BxU8[n] = BxU8[n-1];
       ByU8[n] = ByU8[n-1];
    }

    //Calculate the new output
    BxU8[0] = NewSample;
    ByU8[0] = ACoef8[0] * BxU8[0];

    for(n=1; n<=NCoef; n++)ByU8[0] += ACoef8[n] * BxU8[n] - BCoef8[n] * ByU8[n];

    return ByU8[0];
}
double BiirU_4(double NewSample)
{
    int n;
    //shift the old samples
    for(n=NCoef; n>0; n--)
    {
       BxU4[n] = BxU4[n-1];
       ByU4[n] = ByU4[n-1];
    }

    //Calculate the new output
    BxU4[0] = NewSample;
    ByU4[0] = ACoef4[0] * BxU4[0];

    for(n=1; n<=NCoef; n++)ByU4[0] += ACoef4[n] * BxU4[n] - BCoef4[n] * ByU4[n];

    return ByU4[0];
}
double BiirU_2(double NewSample)
{
    int n;
    //shift the old samples
    for(n=NCoef; n>0; n--)
    {
       BxU2[n] = BxU2[n-1];
       ByU2[n] = ByU2[n-1];
    }

    //Calculate the new output
    BxU2[0] = NewSample;
    ByU2[0] = ACoef2[0] * BxU2[0];

    for(n=1; n<=NCoef; n++)ByU2[0] += ACoef2[n] * BxU2[n] - BCoef2[n] * ByU2[n];

    return ByU2[0];
    //return AyU2[0];
}
void subProcessSleep(int sampleFrames)
{

  	   /* //old way to set the output buffer to 0
  	    auto pitch = getBuffer(pinPitch);
		auto pulseWidth = getBuffer(pinPulseWidth);
		auto phaseMod = getBuffer(pinPhaseMod);
		auto syncIn = getBuffer(pinSyncIn);
		auto syncPitch = getBuffer(pinSyncPitch);
		auto audioOut = getBuffer(pinAudioOut);


		for (int s = sampleFrames; s > 0; --s)
		{
            *audioOut=0.f;
			++pitch;
			++pulseWidth;
			++phaseMod;
			++syncIn;
			++syncPitch;
			++audioOut;
		}*/

    // OscillatorHD sleep process
    if (zeroSamplesCounter > getBlockSize())
	{
		SET_PROCESS2(&OscWT::subProcessNothing);
	}
	else
	{
		auto audioOut = getBuffer(pinAudioOut);

		for (int s = sampleFrames; s > 0; --s)
		{
			*audioOut++ = 0.f;
		}

		zeroSamplesCounter += sampleFrames;
	}


}
virtual void onSetPins() override
{
    hp=pinHP;
    if(pinHpWT2==1)
    {
    PwDc=0;
    hpPw=1.0;
    }
    else
    {
    PwDc=1;
    hpPw=0.0;
    }

    if( pinType !=m_type || pinWnbr !=m_wnbr || pinType2 !=m_type2 || pinWnbr2 !=m_wnbr2 || pinType3 !=m_type3 || pinWnbr3 !=m_wnbr3 || init==0)
    {

        init=1;
        //mcut=-100.f;
        prev_tuning=-100.f;
        prev_tuning2=-100.f;
        Mt = 0.0;
        t = 0.0;
        msync=0.0;


        if( pinType !=m_type || pinWnbr !=m_wnbr)
        {
        m_type=pinType;
        m_wnbr=pinWnbr;
        WaveTable();
        }

        if( pinType2 !=m_type2 || pinWnbr2 !=m_wnbr2)
        {
        m_type2=pinType2;
        m_wnbr2=pinWnbr2;
        WaveTable2();
        }

        if( pinType3 !=m_type3 || pinWnbr3 !=m_wnbr3)
        {
        m_type3=pinType3;
        m_wnbr3=pinWnbr3;
        WaveTable3();
        }
    }


    if( pinOverFactor != m_OverFactor)
    {
    m_OverFactor=pinOverFactor;

    //ResetF();
    //mcut=-100.f;
    prev_tuning=-100.f;
    prev_tuning2=-100.f;
    Mt = 0.0;
    t = 0.0;
    msync=0.0;

        if(sampleRate>=176400) // limit oversampling to 16 *96 k 1.536 ghz
        {
            //if(pinOverFactor<16)OverFactor=pinOverFactor;
            //else
            //{
            OverFactor=pinOverFactor/2;
            if(OverFactor<2)OverFactor=2;
            //}

        }
        else
        {
        OverFactor=pinOverFactor;
        }

        loopI=OverFactor/2;
    }

    if( pinVoltLimit!= m_VoltLimit)
    {
    m_VoltLimit=pinVoltLimit;


        switch (pinVoltLimit)
        {
        case 0:
            VoltLimit=10.f;
            break;
        case 1:
            VoltLimit=10.33333333333f;
            break;
        case 2:
            VoltLimit=10.5f;
            break;
        }

    }

    if( pinVoiceActive.isUpdated() && pinVoiceActive>0.0f && pinResetMode >= 2)
    {
    //mcut=-100.f;
    prev_tuning=-100.f;
    prev_tuning2=-100.f;
    Mt = 0.0;
    t = 0.0;
    msync=0.0;
    }

    //if(pinBypass !=m_Bypass && m_Bypass==false)//pinBypass==true
    if(pinBypass)
    {
    m_Bypass=true;

        prev_tuning=-100.f;
        prev_tuning2=-100.f;
        Mt = 0.0;
        t = 0.0;
        msync=0.0;

        zeroSamplesCounter = 0; // OscillatorHD sleep counter
        SET_PROCESS2(&OscWT::subProcessSleep);
        pinAudioOut.setStreaming(false);
        setSleep(true);
    }
    else
    {

        if( pinEco !=m_Eco || pinW2W3 != m_W2W3 || pinWaveform != m_Waveform || pinSyncMode != m_SyncMode || pinResetMode != m_ResetMode || (!pinBypass && m_Bypass==true))
        {
                    m_Eco=pinEco;
                    m_W2W3=pinW2W3;
                    m_Bypass=false;
                    m_Waveform=pinWaveform;
                    m_SyncMode=pinSyncMode;
                    m_ResetMode=pinResetMode;

                    // ResetF();

                    prev_tuning=-100.f;
                    prev_tuning2=-100.f;
                    Mt = 0.0;
                    t = 0.0;
                    msync=0.0;

                    switch (pinWaveform)
                    {
                    case 0:
                        //setWaveform(SINE);
                        if(pinSyncMode==0)setSubProcess(&OscWT::subProcessSineNoSync);
                        else
                        {
                            if(pinEco==0)
                            {
                                if(pinSyncMode !=2)setSubProcess(&OscWT::subProcessSine);
                                else
                                setSubProcess(&OscWT::subProcessSineSyncExt);
                            }
                            else
                            {
                                if(pinSyncMode !=2)setSubProcess(&OscWT::subProcessSineEco);
                                else
                                setSubProcess(&OscWT::subProcessSineSyncExtEco);
                            }
                        }
                        break;

                    case 1:
                        //setWaveform(SAWTOOTH);
                        if(pinSyncMode==0)setSubProcess(&OscWT::subProcessSawNoSync);
                        else
                        {
                            if(pinEco==0)
                            {
                            if(pinSyncMode !=2)setSubProcess(&OscWT::subProcessSaw);
                            else
                            setSubProcess(&OscWT::subProcessSawSyncExt);
                            }
                            else
                            {
                            if(pinSyncMode !=2)setSubProcess(&OscWT::subProcessSawEco);
                            else
                            setSubProcess(&OscWT::subProcessSawSyncExtEco);
                            }
                        }
                        break;

                    case 2:
                        //setWaveform(RAMP);
                        if(pinSyncMode==0)setSubProcess(&OscWT::subProcessRampNoSync);
                        else
                        {
                            if(pinEco==0)
                            {
                            if(pinSyncMode !=2)setSubProcess(&OscWT::subProcessRamp);
                            else
                            setSubProcess(&OscWT::subProcessRampSyncExt);
                            }
                            else
                            {
                            if(pinSyncMode !=2)setSubProcess(&OscWT::subProcessRampEco);
                            else
                            setSubProcess(&OscWT::subProcessRampSyncExtEco);
                            }
                        }
                        break;

                    case 3:
                        //setWaveform(TRIANGLE);
                        if(pinSyncMode==0)setSubProcess(&OscWT::subProcessTriNoSync);
                        else
                        {
                            if(pinEco==0)
                            {
                                if(pinSyncMode !=2)setSubProcess(&OscWT::subProcessTri);
                                else
                                setSubProcess(&OscWT::subProcessTriSyncExt);
                            }
                            else
                            {
                                if(pinSyncMode !=2)setSubProcess(&OscWT::subProcessTriEco);
                                else
                                setSubProcess(&OscWT::subProcessTriSyncExtEco);
                            }
                        }
                        break;

                    case 4:
                        //setWaveform(PULSE);
                         if(pinW2W3==0)
                         {
                            if(pinSyncMode==0)setSubProcess(&OscWT::subProcessPulseNoSync);
                            else
                            {
                                if(pinEco==0)
                                {
                                    if(pinSyncMode !=2)setSubProcess(&OscWT::subProcessPulse);
                                    else
                                    setSubProcess(&OscWT::subProcessPulseSyncExt);
                                }
                                else
                                {
                                    if(pinSyncMode !=2)setSubProcess(&OscWT::subProcessPulseEco);
                                    else
                                    setSubProcess(&OscWT::subProcessPulseSyncExtEco);
                                }
                            }
                         }
                         else
                         {
                            if(pinSyncMode==0)setSubProcess(&OscWT::subProcessW2W3NoSync);
                            else
                            {
                                if(pinEco==0)
                                {
                                    if(pinSyncMode !=2)setSubProcess(&OscWT::subProcessW2W3);
                                    else
                                    setSubProcess(&OscWT::subProcessW2W3SyncExt);
                                }
                                else
                                {
                                    if(pinSyncMode !=2)setSubProcess(&OscWT::subProcessW2W3Eco);
                                    else
                                    setSubProcess(&OscWT::subProcessW2W3SyncExtEco);
                                }
                            }
                         }

                        break;

                    case 5:
                        //setWaveform(White Noise);
                        setSubProcess(&OscWT::subProcessWhiteNoise);
                        break;

                    case 6:
                        //setWaveform(Pink Noise);
                        setSubProcess(&OscWT::subProcessPinkNoise);
                        break;
                    }
                pinAudioOut.setStreaming(true);
                setSleep(false);
       }

    }

}
};
namespace
{
	auto r = Register<OscWT>::withId(L"CK WT Oscillator");
}
