#pragma once
#include <QString>
#include <memory>

// One instance per capture stream. Only the capture thread calls process().
class Isolation {
	struct Worker;
	std::unique_ptr< Worker > worker;

public:
	static QString benchmark(int mode, const QString &reference, bool gpu, int adapter = -1);
	static QString directory();
	static QString check(int mode, const QString &reference, bool gpu = false);
	Isolation(int mode, QString reference, bool gpu, int adapter = -1);
	~Isolation();
	void process(short *audio, bool muted, unsigned session);
};
