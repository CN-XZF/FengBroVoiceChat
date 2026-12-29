#include "RoomCalibration.h"
#include "AdaptiveGate.h"
#include <QApplication>
#include <cassert>
#include <cstdio>
#include <limits>
using namespace RoomGate;

void feed(int amplitude) {
	for (int frame = 0; frame < frames; ++frame) {
		short s[480];
		int level = frame % 3 == 0 ? amplitude/4 : amplitude;
		for (int i=0;i<480;i++)s[i]=short(i%2 ? -level : level);
		assert(VoiceEnrollment::capture(s));
		for (auto v:s) assert(!v);
	}
	assert(VoiceEnrollment::wav().isEmpty());
}
int main(int argc, char**argv){
	QApplication app(argc, argv);
	assert((!Profile{-20,-24}.valid()));
	assert((!Profile{-100,-90}.valid()));
	assert((!Profile{INT_MAX,INT_MIN}.valid()));
	Levels invalid{};
	assert(!calibrate(invalid,invalid).valid());
	invalid.fill(-96.f);
	assert(!usable(invalid));
	invalid[4]=std::numeric_limits<float>::quiet_NaN();
	assert(!usable(invalid));
	Profile p{-20,-32};
	Gate g;
	assert(!g.process(p,-30,true,40));
	assert(!g.process(p,-15,false,40));
	assert(g.process(p,-15,true,40));
	for(int i=0;i<9;i++)g.process(p,-30,true,40);
	assert(!g.active);
	assert(g.process(p,-15,true,40));
	assert(!g.process(p,-60,false,0));
	assert(g.process(p,-15,true,40));
	assert(!g.process(p,NAN,true,40));
	short unchanged[480]{12};
	assert(!VoiceEnrollment::capture(unchanged) && unchanged[0]==12);
	{
		QDialog cancel;
		QTimer::singleShot(0,&cancel,&QDialog::reject);
		assert(!measure(cancel));
		assert(!VoiceEnrollment::privateMode.load());
	}
	QDialog dialog;
	QTimer driver;
	int phase = 0;
	auto press=[&](QString text){
		for (auto button:dialog.findChildren<QPushButton*>())
			if(button->text()==text && button->isEnabled() && !button->isHidden()){button->click();return true;}
		return false;
	};
	QObject::connect(&driver,&QTimer::timeout,&dialog,[&]{
		if(phase==0 && press("测量本人")) ++phase;
		else if(phase==1 && VoiceEnrollment::measuring){feed(0);++phase;}
		else if(phase==2 && press("重测")) ++phase;
		else if(phase==3 && press("测量本人")) ++phase;
		else if(phase==4 && VoiceEnrollment::measuring){feed(3000);++phase;}
		else if(phase==5 && press("测量邻座")) ++phase;
		else if(phase==6 && VoiceEnrollment::measuring){feed(500);++phase;}
		else if(phase==7 && press("采用校准")) ++phase;
	});
	driver.start(25);
	QTimer::singleShot(9500,&dialog,&QDialog::reject);
	auto value=measure(dialog, [](QDialog *d) {assert(d->layout());});driver.stop();
	assert(phase==8 && value && value->valid());
	assert(!VoiceEnrollment::privateMode && VoiceEnrollment::pcm.isEmpty() && !VoiceEnrollment::progress());
	for(float db: VoiceEnrollment::levels) assert(db==0.f);
	VoiceEnrollment::privateMode = true;
	VoiceEnrollment::begin();
	short data[480]{};
	for(int i=0;i<300;i++)VoiceEnrollment::capture(data);
	assert(VoiceEnrollment::wav().size()==288044);
	VoiceEnrollment::reset();VoiceEnrollment::privateMode = false;
	printf("PASS: calibration, muted capture, cancel, invalid levels, retry, gated onset, tail, cleanup, WAV. Measured %d/%d dB, gate %.1f dB\n",value->local,value->room,value->open());
}
