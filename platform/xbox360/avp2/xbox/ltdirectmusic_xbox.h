// avp360: ILTDirectMusicMgr on top of dmusic (GothicKit's DirectMusic reimplementation, patched for the Xbox 360:
// big-endian files, sequence/mute tracks and segment end notifications). It follows the LithTech manager
// (ltdirectmusic_impl.cpp): the level's control file defines intensities (a list of segments, how many times to loop
// them and the intensity that follows) and the transitions between them; at the end of each primary segment the
// command queue says what plays next. The music is rendered at 48 kHz into the MSS mixer (avp360_music_mix).
// Secondary segments, motifs and reverb are accepted but not played.
#ifndef AVP360_LTDIRECTMUSIC_XBOX_H
#define AVP360_LTDIRECTMUSIC_XBOX_H

#include "iltdirectmusic.h"

struct AvpMusicLevel;	// ltdirectmusic_xbox.cpp

class CLTDirectMusicMgr : public ILTDirectMusicMgr
{
public:
	CLTDirectMusicMgr();
	virtual ~CLTDirectMusicMgr();

	virtual LTRESULT Init();
	virtual LTRESULT Term();
	virtual LTRESULT InitLevel(const char *sWorkingDirectory, const char *sControlFileName, const char *sDefine1 = NULL,
		const char *sDefine2 = NULL, const char *sDefine3 = NULL);
	virtual LTRESULT TermLevel();
	virtual LTRESULT Play();
	virtual LTRESULT Stop(const LTDMEnactTypes nStart = LTDMEnactDefault);
	virtual LTRESULT Pause(const LTDMEnactTypes = LTDMEnactDefault) { return LT_OK; }
	virtual LTRESULT UnPause() { return LT_OK; }
	virtual LTRESULT SetVolume(const long nVolume);
	virtual LTRESULT ChangeIntensity(const int nNewIntensity, const LTDMEnactTypes nStart = LTDMEnactInvalid);
	virtual LTRESULT PlaySecondary(const char *, const LTDMEnactTypes = LTDMEnactDefault) { return LT_OK; }
	virtual LTRESULT StopSecondary(const char * = NULL, const LTDMEnactTypes = LTDMEnactDefault) { return LT_OK; }
	virtual LTRESULT PlayMotif(const char *, const char *, const LTDMEnactTypes = LTDMEnactDefault) { return LT_OK; }
	virtual LTRESULT StopMotif(const char *, const char * = NULL, const LTDMEnactTypes = LTDMEnactDefault) { return LT_OK; }
	virtual int GetCurIntensity();
	virtual LTDMEnactTypes StringToEnactType(const char *sName);
	virtual void EnactTypeToString(LTDMEnactTypes nType, char *sName);
	virtual int GetNumIntensities();
	virtual int GetInitialIntensity();
	virtual int GetInitialVolume();
	virtual int GetVolumeOffset();

private:
	bool m_bInitialized;
	AvpMusicLevel *m_pLevel;
};

#endif
