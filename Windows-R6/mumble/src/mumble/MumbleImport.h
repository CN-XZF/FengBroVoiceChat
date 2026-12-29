#pragma once
#include "Cert.h"
#include "JSONSerialization.h"
#include "Settings.h"
#include <QDateTime>
#include <QDir>
#include <QFileInfo>
#include <QSaveFile>
#include <QSqlDatabase>
#include <QSqlError>
#include <QSqlQuery>
#include <QSqlRecord>
#include <QStandardPaths>
#include <QUuid>
#include <stdexcept>
#include "Global.h"

namespace MumbleImport {
enum Field { Identity, Nickname, Favorites, Friends, Tokens, Audio, Shortcuts, Count };
inline QString databaseFile(const QDir &dir) {
	for (auto name : { QStringLiteral("mumble.sqlite"), QStringLiteral(".mumble.sqlite") }) {
		auto path = dir.filePath(name);
		if (QFileInfo(path).isFile())
			return path;
	}
	return {};
}
inline QString discover() {
	QString best;
	int score = 0;
	QStringList bases{ qEnvironmentVariable("LOCALAPPDATA"), qEnvironmentVariable("APPDATA"),
					   QStandardPaths::writableLocation(QStandardPaths::GenericConfigLocation),
					   QStandardPaths::writableLocation(QStandardPaths::GenericDataLocation) };
	for (const auto &base : bases) {
		if (base.isEmpty())
			continue;
		for (auto suffix : { QStringLiteral("Mumble/Mumble"), QStringLiteral("Mumble"),
							 QStringLiteral("Mumble.org/Mumble"), QStringLiteral("mumble") }) {
			QDir dir(QDir(base).filePath(suffix));
			int value = int(dir.exists(QStringLiteral("mumble_settings.json"))) * 2 + int(!databaseFile(dir).isEmpty());
			if (value > score) {
				best  = dir.absolutePath();
				score = value;
			}
		}
	}
	return best;
}
struct Table {
	QString select, insert;
	QList< QVariantList > rows;
};
inline void require(bool ok, const QString &why) {
	if (!ok)
		throw std::runtime_error(why.toUtf8().constData());
}
struct ConnectionName {
	QString id = QUuid::createUuid().toString();
	~ConnectionName() {
		if (QSqlDatabase::contains(id))
			QSqlDatabase::removeDatabase(id);
	}
};
struct Plan {
	bool take[Count]{};
	Settings incoming;
	QList< Table > tables;
	QString backup;
	int added = 0, skipped = 0;
	void read(const QDir &dir) {
		require(dir.exists(), QStringLiteral("请选择原版 Mumble 数据目录。"));
		if (take[Identity] || take[Nickname] || take[Audio] || take[Shortcuts]) {
			QFile file(dir.filePath(QStringLiteral("mumble_settings.json")));
			require(file.size() > 0 && file.size() <= 32 * 1024 * 1024 && file.open(QIODevice::ReadOnly),
					QStringLiteral("找不到可用的 mumble_settings.json，请检查数据目录或取消相应选项。"));
			try {
				const auto doc = nlohmann::json::parse(file.readAll().toStdString());
				nlohmann::json selected;
				selected["settings_version"] = doc.at("settings_version");
				if (take[Identity] && doc.contains("certificate"))
					selected["certificate"] = doc.at("certificate");
				if (take[Nickname] && doc.contains("last_connection"))
					selected["last_connection"] = doc.at("last_connection");
				if (take[Audio] && doc.contains("audio"))
					selected["audio"] = doc.at("audio");
				if (take[Shortcuts] && doc.contains("shortcuts"))
					selected["shortcuts"] = doc.at("shortcuts");
				selected.get_to(incoming);
			} catch (const std::exception &) {
				throw std::runtime_error("原版配置格式异常或版本不兼容，未写入。");
			}
			require(!take[Identity] || CertWizard::validateCert(incoming.kpCertificate),
					QStringLiteral("源配置中没有有效的个人证书和私钥。可取消证书选项后重试。"));
			if (take[Nickname] && incoming.qsUsername.trimmed().isEmpty()) {
				take[Nickname] = false;
				++skipped;
			}
			if (take[Audio]) {
				const int f = incoming.iFramesPerPacket;
				require((f == 1 || f == 2 || f == 4 || f == 6) && incoming.iQuality >= 8000
							&& incoming.iQuality <= 512000 && incoming.fVolume >= 0 && incoming.fVolume <= 4
							&& incoming.fVADmin >= 0 && incoming.fVADmax <= 1 && incoming.fVADmin <= incoming.fVADmax
							&& incoming.iVoiceHold >= 0 && incoming.iVoiceHold <= 1000 && incoming.iMinLoudness > 0
							&& incoming.iMinLoudness <= 32768,
						QStringLiteral("原版音频参数超出支持范围，请取消音频选项。"));
			}
		}
		if (take[Favorites])
			tables.append(
				Table{ QStringLiteral("SELECT name,hostname,port,username FROM servers WHERE length(hostname)>0 AND "
									  "port BETWEEN 1 AND 65535"),
					   QStringLiteral("INSERT OR IGNORE INTO servers(name,hostname,port,username,password) "
									  "SELECT x.n,x.h,x.p,x.u,'' FROM (SELECT ? AS n,? AS h,? AS p,? AS u) AS x "
									  "WHERE NOT EXISTS (SELECT 1 FROM servers WHERE hostname=x.h COLLATE NOCASE "
									  "AND port=x.p AND coalesce(username,'')=coalesce(x.u,''))"),
					   {} });
		if (take[Friends])
			tables.append(
				Table{ QStringLiteral("SELECT name,hash FROM friends WHERE length(name)>0 AND length(hash)>0"),
					   QStringLiteral("INSERT OR IGNORE INTO friends(name,hash) VALUES(?,?)"),
					   {} });
		if (take[Tokens])
			tables.append(
				Table{ QStringLiteral("SELECT digest,token FROM tokens WHERE length(digest)>0 AND length(token)>0"),
					   QStringLiteral(
						   "INSERT OR IGNORE INTO tokens(digest,token) SELECT x.d,x.t FROM (SELECT ? AS d,? AS t) AS x "
						   "WHERE NOT EXISTS (SELECT 1 FROM tokens WHERE digest=x.d AND token=x.t)"),
					   {} });
		if (tables.isEmpty())
			return;
		const QString path = databaseFile(dir);
		require(!path.isEmpty(), QStringLiteral("该目录没有 mumble.sqlite，请另选目录或取消收藏、好友和令牌。"));
		require(QFileInfo(path) != QFileInfo(QSqlDatabase::database(QStringLiteral("main")).databaseName()),
				QStringLiteral("选中了本客户端正在使用的数据库。"));
		ConnectionName name;
		auto db = QSqlDatabase::addDatabase(QStringLiteral("QSQLITE"), name.id);
		db.setDatabaseName(path);
		db.setConnectOptions(QStringLiteral("QSQLITE_OPEN_READONLY"));
		require(db.open(), QStringLiteral("无法只读打开原版数据库。"));
		QSqlQuery query(db);
		query.exec(QStringLiteral("PRAGMA trusted_schema=OFF"));
		for (auto &table : tables) {
			require(query.exec(table.select), QStringLiteral("原版数据库缺少所选表或无法读取，请检查版本。"));
			while (query.next()) {
				require(table.rows.size() < 50000, QStringLiteral("数据条数超过导入限制。"));
				QVariantList row;
				for (int i = 0; i < query.record().count(); i++)
					row << query.value(i);
				table.rows.append(row);
			}
			require(!query.lastError().isValid(), QStringLiteral("读取原版数据库时出错。"));
		}
	}
	void commit() {
		auto db = QSqlDatabase::database(QStringLiteral("main"));
		require(db.isOpen(), QStringLiteral("本地数据库未打开。"));
		backup = Global::get().qdBasePath.filePath(
			QStringLiteral("import-backups/")
			+ QDateTime::currentDateTime().toString(QStringLiteral("yyyyMMdd-hhmmss-zzz")));
		require(QDir().mkpath(backup), QStringLiteral("无法创建备份目录。"));
		QDir dir(backup);
		QFile::setPermissions(backup, QFile::ReadOwner | QFile::WriteOwner | QFile::ExeOwner);
		QSaveFile out(dir.filePath(QStringLiteral("mumble_settings.json")));
		require(out.open(QIODevice::WriteOnly), QStringLiteral("无法备份当前配置。"));
		out.setPermissions(QFile::ReadOwner | QFile::WriteOwner);
		QByteArray data = QByteArray::fromStdString(nlohmann::json(Global::get().s).dump(2));
		require(out.write(data) == data.size() && out.commit(), QStringLiteral("写入配置备份失败。"));
		QSqlQuery snapshot(db);
		const QString dest = dir.filePath(QStringLiteral("mumble.sqlite"));
		snapshot.prepare(QStringLiteral("VACUUM INTO ?"));
		snapshot.addBindValue(dest);
		require(snapshot.exec(), QStringLiteral("数据库备份失败，未执行导入。请断开连接后重试。"));
		snapshot.finish();
		QFile::setPermissions(dest, QFile::ReadOwner | QFile::WriteOwner);
		if (tables.isEmpty())
			return;
		require(db.transaction(), QStringLiteral("本地数据库繁忙。"));
		try {
			for (const auto &table : tables) {
				QSqlQuery q(db);
				require(q.prepare(table.insert), QStringLiteral("本地数据表不兼容。"));
				for (const auto &row : table.rows) {
					for (int i = 0; i < row.size(); i++)
						q.bindValue(i, row[i]);
					require(q.exec(), QStringLiteral("导入失败，已撤销本次数据库写入。"));
					if (q.numRowsAffected() > 0)
						++added;
					else
						++skipped;
				}
			}
			require(db.commit(), QStringLiteral("提交导入失败。"));
		} catch (...) {
			db.rollback();
			throw;
		}
	}
	void merge(Settings &s) {
		if (take[Identity]) {
			s.kpCertificate = incoming.kpCertificate;
			++added;
		}
		if (take[Nickname]) {
			s.qsUsername = incoming.qsUsername.trimmed();
			++added;
		}
		if (take[Identity] || take[Nickname])
			s.bAutoConnect = false;
		if (take[Audio]) {
			s.iQuality                  = incoming.iQuality;
			s.iMinLoudness              = incoming.iMinLoudness;
			s.fVolume                   = incoming.fVolume;
			s.iFramesPerPacket          = incoming.iFramesPerPacket;
			s.iVoiceHold                = incoming.iVoiceHold;
			s.fVADmin                   = incoming.fVADmin;
			s.fVADmax                   = incoming.fVADmax;
			s.vsVAD                     = incoming.vsVAD;
			s.noiseCancelMode           = incoming.noiseCancelMode;
			s.iSpeexNoiseCancelStrength = qBound(-60, incoming.iSpeexNoiseCancelStrength, 0);
			s.bAllowLowDelay            = incoming.bAllowLowDelay;
			++added;
		}
		if (take[Shortcuts]) {
			for (const auto &item : incoming.qlShortcuts) {
				bool conflict = item.isServerSpecific() || item.qlButtons.empty();
				for (const auto &old : s.qlShortcuts)
					if (old.qlButtons == item.qlButtons) {
						conflict = true;
						break;
					}
				if (conflict) {
					++skipped;
					continue;
				}
				s.qlShortcuts.append(item);
				++added;
			}
		}
	}
};
} // namespace MumbleImport
