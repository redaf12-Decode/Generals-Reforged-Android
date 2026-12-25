/*
**	Command & Conquer Generals Zero Hour(tm)
**	Copyright 2025 Electronic Arts Inc.
**
**	This program is free software: you can redistribute it and/or modify
**	it under the terms of the GNU General Public License as published by
**	the Free Software Foundation, either version 3 of the License, or
**	(at your option) any later version.
**
**	This program is distributed in the hope that it will be useful,
**	but WITHOUT ANY WARRANTY; without even the implied warranty of
**	MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
**	GNU General Public License for more details.
**
**	You should have received a copy of the GNU General Public License
**	along with this program.  If not, see <http://www.gnu.org/licenses/>.
*/
// Modified 2025-2026 by Olcay Seygan for Zero Hour Reforged; see the git history.
// Modified 2026 by İlyas Akın for the macOS/Linux port; see NOTICE.md and the git history.

////////////////////////////////////////////////////////////////////////////////
//																																						//
//  (c) 2001-2003 Electronic Arts Inc.																				//
//																																						//
////////////////////////////////////////////////////////////////////////////////

// View.h /////////////////////////////////////////////////////////////////////////////////////////
// A "view", or window, into the World
// Author: Michael S. Booth, February 2001
///////////////////////////////////////////////////////////////////////////////////////////////////

#pragma once

#ifndef _VIEW_H_
#define _VIEW_H_

// INCLUDES ///////////////////////////////////////////////////////////////////////////////////////
#include "Common/GameCommon.h"
#include "Common/GameType.h"
#include "Common/Snapshot.h"
#include "Lib/BaseType.h"
#include "WW3D2/coltype.h"			///< we don't generally do this, but we need the W3D collision types

#define DEFAULT_VIEW_WIDTH 640
#define DEFAULT_VIEW_HEIGHT 480
#define DEFAULT_VIEW_ORIGIN_X 0
#define DEFAULT_VIEW_ORIGIN_Y 0

// FORWARD DECLARATIONS ///////////////////////////////////////////////////////////////////////////
class Drawable;
class ViewLocation;
class Thing;
class Waypoint;
class LookAtTranslator;
struct RememberedStructure;
enum FilterModes : Int;			// CommandXlat.h; named in the virtuals below before any definition is seen
enum FilterTypes : Int;

// The wheel's reach, as multiples of the map's own numbers: it may go this far past the map's maximum
// camera height, and this far under GameData.ini's MinCameraHeight towards the ground.  Both were the
// only limits the game had; the launcher's -cameraZoomOut/-cameraZoomIn scale them, and these are what
// "100%" means there and what an absent switch keeps.  The 1.25 is the closest floor the owner settled
// on after a 2026-11-22 look at six stills (MinCameraHeight 120 becomes 150); it was 0.75, a floor of 90.
#define VIEW_ZOOM_OUT_LIMIT_FACTOR (2.9f)
#define VIEW_CLOSEST_ZOOM_FACTOR (1.25f)

/** A manual zoom ceiling after the launcher's cap: {@code gameLimit} - what that input could reach
 * before the cap existed - scaled by the percentage, but never under {@code mapFraming}, the height the
 * map opens at.  A cap tighter than its author's framing would cut into the view the map was built
 * around, and 0 (no switch) keeps the game's own. */
inline Real View_zoomCeilingFor( Real gameLimit, Real mapFraming, Real percent )
{
	if( percent <= 0.0f )
		return gameLimit;
	const Real scaled = gameLimit * percent / 100.0f;
	return scaled > mapFraming ? scaled : mapFraming;
}

/** The closest above ground the wheel may reach: GameData.ini's MinCameraHeight times 1.25, divided by
 * the launcher's -cameraZoomIn percentage - 200 is twice as close, 50 half as close - and 0 keeps the
 * game's own.  A divisor because the player's question is how close they may get, and a larger
 * number there should mean closer, not further. */
inline Real View_zoomInLimitFor( Real minCameraHeight, Real percent )
{
	const Real gameLimit = minCameraHeight * VIEW_CLOSEST_ZOOM_FACTOR;
	if( percent <= 0.0f )
		return gameLimit;
	return gameLimit * 100.0f / percent;
}

// ------------------------------------------------------------------------------------------------
// ------------------------------------------------------------------------------------------------
// ------------------------------------------------------------------------------------------------
enum PickType
{
	PICK_TYPE_TERRAIN						= COLL_TYPE_0,
	PICK_TYPE_SELECTABLE				= COLL_TYPE_1,
	PICK_TYPE_SHRUBBERY					= COLL_TYPE_2,
	PICK_TYPE_MINES							= COLL_TYPE_3,	// mines aren't normally selectable, but workers/dozers need to
	PICK_TYPE_FORCEATTACKABLE		= COLL_TYPE_4,
	PICK_TYPE_ALL_DRAWABLES			= (PICK_TYPE_SELECTABLE | PICK_TYPE_SHRUBBERY | PICK_TYPE_MINES | PICK_TYPE_FORCEATTACKABLE)
};

// ------------------------------------------------------------------------------------------------
/** A blast bending the picture around it, as the ScreenDistortion FX nugget describes it: the frame
	* drawn in toward the point for PullFrames, then a ring travelling out to Radius over WaveFrames
	* and pushing the picture outward as it passes.  Radius is in world units; the strengths and the
	* ring's width are fractions of it. */
// ------------------------------------------------------------------------------------------------
struct ScreenDistortionInfo
{
	Real m_radius;
	DurationFrames m_pullFrames;
	DurationFrames m_waveFrames;
	Real m_pullStrength;
	Real m_waveStrength;
	Real m_waveWidth;
};

// ------------------------------------------------------------------------------------------------
/** The implementation of common view functionality. */
// ------------------------------------------------------------------------------------------------
class View : public Snapshot
{

public:

	/// Add an impulse force to shake the camera
	enum CameraShakeType 
	{ 
		SHAKE_SUBTLE = 0, 
		SHAKE_NORMAL, 
		SHAKE_STRONG, 
		SHAKE_SEVERE, 
		SHAKE_CINE_EXTREME,		//Added for cinematics ONLY
		SHAKE_CINE_INSANE,		//Added for cinematics ONLY
		SHAKE_COUNT 
	};

  // Return values for worldToScreenTriReturn
  enum WorldToScreenReturn
  {
    WTS_INSIDE_FRUSTUM = 0, // On the screen (inside frustum of camera)
    WTS_OUTSIDE_FRUSTUM,    // Return is valid but off the screen (outside frustum of camera)
    WTS_INVALID,            // No transform possible

    WTS_COUNT
  };

public:

	View( void );
	virtual ~View( void );

	virtual void init( void );
	virtual void reset( void );
	virtual UnsignedInt getID( void ) { return m_id; }

	virtual void setZoomLimited( Bool limit ) { m_zoomLimited = limit; }			///< limit the zoom height
	virtual Bool isZoomLimited( void ) { return m_zoomLimited; }							///< get status of zoom limit

	/// pick drawable given the screen pixel coords.  If force attack, picks bridges as well.
	virtual Drawable *pickDrawable( const ICoord2D *screen, Bool forceAttack, PickType pickType ) = 0;

	/// the building whose picture in the fog is under these pixel coords (FogOrder.h); FALSE for none
	virtual Bool pickRememberedStructure( const ICoord2D *screen, RememberedStructure *remembered ) { return FALSE; }

	/// all drawables in the 2D screen region will call the 'callback'
	virtual Int iterateDrawablesInRegion( IRegion2D *screenRegion,
																				Bool (*callback)( Drawable *draw, void *userData ),
																				void *userData ) = 0;

	/** project the 4 corners of this view into the world and return each point as a parameter,
			the world points are at the requested Z */
	virtual void getScreenCornerWorldPointsAtZ( Coord3D *topLeft, Coord3D *topRight,
																							Coord3D *bottomLeft, Coord3D *bottomRight,
																							Real z );

	virtual void setWidth( Int width ) { m_width = width; }
	virtual Int getWidth( void ) { return m_width; }
	virtual void setHeight( Int height ) { m_height = height; }
	virtual Int getHeight( void ) { return m_height; }
	virtual void setOrigin( Int x, Int y) { m_originX=x; m_originY=y;}				///< Sets location of top-left view corner on display 
	virtual void getOrigin( Int *x, Int *y) { *x=m_originX; *y=m_originY;}			///< Return location of top-left view corner on display

	virtual void forceRedraw() = 0;

	virtual void lookAt( const Coord3D *o );														///< Center the view on the given coordinate
	virtual void initHeightForMap( void ) {};														///<  Init the camera height for the map at the current position.
	virtual void scrollBy( Coord2D *delta );														///< Shift the view by the given delta

	virtual void moveCameraTo(const Coord3D *o, Int frames, Int shutter, Bool orient, Real easeIn, Real easeOut) { lookAt( o ); }
	virtual void moveCameraAlongWaypointPath(Waypoint *way, Int frames, Int shutter, Bool orient, Real easeIn, Real easeOut) { }
	virtual Bool isCameraMovementFinished( void ) { return TRUE; }
	virtual Bool isCameraMoving( void ) { return FALSE; }						///< a scripted move, zoom, pitch or rotation under way (LogicThread::ClientBlock)
        virtual Bool isCameraInputLocked( void ) const;                                 ///< the script or a cinematic owns the camera: player input must not move it
	virtual Bool isCameraMotionBlurring( void ) { return FALSE; }		///< an in or out motion blur, which isCameraMovementFinished counts as finished
	virtual void cameraModFinalZoom(Real finalZoom, Real easeIn, Real easeOut){}; ///< Final zoom for current camera movement.
	virtual void cameraModRollingAverage(Int framesToAverage){}; ///< Number of frames to average movement for current camera movement.
	virtual void cameraModFinalTimeMultiplier(Int finalMultiplier){}; ///< Final time multiplier for current camera movement.
	virtual void cameraModFinalPitch(Real finalPitch, Real easeIn, Real easeOut){};	 ///< Final pitch for current camera movement.
	virtual void cameraModFreezeTime(void){ }					///< Freezes time during the next camera movement.
	virtual void cameraModFreezeAngle(void){ }					///< Freezes time during the next camera movement.
	virtual void cameraModLookToward(Coord3D *pLoc){}			///< Sets a look at point during camera movement.
	virtual void cameraModFinalLookToward(Coord3D *pLoc){}			///< Sets a look at point during camera movement.
	virtual void cameraModFinalMoveTo(Coord3D *pLoc){ };			///< Sets a final move to.

	// (gth) C&C3 animation controled camera feature
	virtual void cameraEnableSlaveMode(const AsciiString & thingtemplateName, const AsciiString & boneName) {}
	virtual void cameraDisableSlaveMode(void) {}
	virtual	void Add_Camera_Shake(const Coord3D & position,float radius, float duration, float power) {}
	virtual enum FilterModes getViewFilterMode(void) {return (enum FilterModes)0;}			///< Turns on viewport special effect (black & white mode)
	virtual enum FilterTypes getViewFilterType(void) {return (enum FilterTypes)0;}			///< Turns on viewport special effect (black & white mode)
	virtual Bool setViewFilterMode(enum FilterModes filterMode) { return FALSE; }			///< Turns on viewport special effect (black & white mode)
	virtual void setViewFilterPos(const Coord3D *pos) { };			///<  Passes a position to the special effect filter.
	virtual Bool setViewFilter(	enum FilterTypes filter) { return FALSE;}			///< Turns on viewport special effect (black & white mode)

	virtual void setFadeParameters(Int fadeFrames, Int direction) { };
	virtual void set3DWireFrameMode(Bool enable) { };

 	virtual void resetCamera(const Coord3D *location, Int frames, Real easeIn, Real easeOut) {}; ///< Move camera to location, and reset to default angle & zoom.
 	virtual void rotateCamera(Real rotations, Int frames, Real easeIn, Real easeOut) {}; ///< Rotate camera about current viewpoint.
	virtual void rotateCameraTowardObject(ObjectID id, Int milliseconds, Int holdMilliseconds, Real easeIn, Real easeOut) {};	///< Rotate camera to face an object, and hold on it
	virtual void rotateCameraTowardPosition(const Coord3D *pLoc, Int milliseconds, Real easeIn, Real easeOut, Bool reverseRotation) {};	///< Rotate camera to face a location.
	virtual Bool isTimeFrozen(void){ return false;}					///< Freezes time during the next camera movement.
	virtual Int	 getTimeMultiplier(void) {return 1;};				///< Get the time multiplier.
	virtual void setTimeMultiplier(Int multiple) {}; ///< Set the time multiplier.
	virtual void setDefaultView(Real pitch, Real angle, Real maxHeight) {};
	virtual void zoomCamera( Real finalZoom, Int milliseconds, Real easeIn, Real easeOut ) {};
	virtual void pitchCamera( Real finalPitch, Int milliseconds, Real easeIn, Real easeOut ) {};

	virtual void setAngle( Real angle );																///< Rotate the view around the up axis to the given angle
	virtual Real getAngle( void ) { return m_angle; }
	virtual void setPitch( Real angle );																///< Rotate the view around the horizontal axis to the given angle
	virtual Real getPitch( void ) { return m_pitchAngle; }							///< Return current camera pitch
	virtual void setAngleAndPitchToDefault( void );											///< Set the view angle back to default 
	virtual void getPosition(Coord3D *pos)	{ *pos=m_pos;}							///< Returns position camera is looking at (z will be zero)
	/// A finger drag moves the ground under it 1:1, which scrollBy()'s normalized edge-scroll
	/// amount cannot express: the touch layer hands over the new camera centre directly.
	virtual void setCameraCenter( const Coord3D *pos ) { setPosition( pos ); }

	virtual const Coord3D& get3DCameraPosition() const = 0;							///< Returns the actual camera position

	virtual Real getZoom() { return m_zoom; }
	virtual void setZoom(Real z) { m_zoom = z; }
	virtual Real getHeightAboveGround() { return m_heightAboveGround; }
	/// the zoom range the user's own pinch may reach; see View.cpp's ZOOM_STEP_HEIGHT
	virtual Real getMaxHeightAboveGround() const { return m_maxHeightAboveGround; }
	virtual Real getMinHeightAboveGround() const { return m_minHeightAboveGround; }
	/// The furthest above ground this match's wheel may reach, after the launcher's camera cap;
	/// the map's own framing can raise it, never the cap lower.
	virtual Real getZoomOutLimit( void ) const { return View_zoomCeilingFor( m_maxHeightAboveGround * VIEW_ZOOM_OUT_LIMIT_FACTOR, m_maxHeightAboveGround, m_zoomOutPercent ); }
	/// The furthest the touch pinch may reach, under the same cap.  Its own ceiling is the map's, not
	/// the wheel's 2.9 times it, so the phone keeps the reach it had before the cap existed.
	virtual Real getTouchZoomOutLimit( void ) const { return View_zoomCeilingFor( m_maxHeightAboveGround, m_maxHeightAboveGround, m_zoomOutPercent ); }
	virtual Real getZoomOutPercent( void ) const { return m_zoomOutPercent; }	///< the launcher's -cameraZoomOut; 0 is the game's own
	virtual Real getZoomInPercent( void ) const { return m_zoomInPercent; }		///< the launcher's -cameraZoomIn; 0 is the game's own
	virtual void setHeightAboveGround(Real z) { m_heightAboveGround = z; }
	virtual void zoomIn( Real steps = 1.0f );														///< Zoom in, closer to the ground, limit to min
	virtual void zoomOut( Real steps = 1.0f );													///< Zoom out, farther away from the ground, limit to max
	virtual void anchorZoomAt( const ICoord2D *pixel ) { }											///< ZoomToCursor: hold the ground under this pixel there while the zoom settles
	virtual void setZoomToDefault( void ) { }														///< Set zoom to default value
	virtual void setZoomToMax( void ) { }																///< Set zoom as far out as the player may zoom by hand
	virtual void setZoomToHeight( Real heightAboveGround ) { }								///< Frame the camera at this height above the terrain
	virtual Real getZoomForHeight( Real heightAboveGround ) { return m_zoom; }		///< the zoom setZoomToHeight would set, without setting it
	void setZoomToStart( Bool shellMap );																	///< the zoom a match opens at: max under StartAtMaxZoom, else START_CAMERA_HEIGHT
	virtual void setOkToAdjustHeight( Bool val ) { m_okToAdjustHeight = val; }	///< Set this to adjust camera height
	void setHeightSettleSeconds( Real seconds ) { m_heightSettleSeconds = seconds; }	///< settle the height on this time constant, 0 for CameraAdjustSpeed

	// for debugging
	virtual Real getTerrainHeightUnderCamera() { return m_terrainHeightUnderCamera; }
	virtual void setTerrainHeightUnderCamera(Real z) { m_terrainHeightUnderCamera = z; }
	virtual Real getCurrentHeightAboveGround() { return m_currentHeightAboveGround; }
	virtual void setCurrentHeightAboveGround(Real z) { m_currentHeightAboveGround = z; }

	virtual void setFieldOfView( Real angle ) { m_FOV = angle; }				///< Set the horizontal field of view angle
	virtual Real getFieldOfView( void ) { return m_FOV; }								///< Get the horizontal field of view angle

  Bool worldToScreen( const Coord3D *w, ICoord2D *s ) { return worldToScreenTriReturn( w, s ) == WTS_INSIDE_FRUSTUM; }	///< Transform world coordinate "w" into screen coordinate "s"
  virtual WorldToScreenReturn worldToScreenTriReturn(const Coord3D *w, ICoord2D *s ) = 0; ///< Like worldToScreen(), but with a more informative return value
	/** Where a world point stands on the screen, unrounded, and how many pixels a world unit square to the
		* camera spans there.  FALSE for a point the camera cannot see past its clip planes. */
	virtual Bool worldToScreenScaled( const Coord3D &world, Coord2D *pixel, Real *pixelsPerUnit ) = 0;
	virtual void screenToWorld( const ICoord2D *s, Coord3D *w ) = 0;										///< Transform screen coordinate "s" into world coordinate "w"
	/// Transform a screen coord to a point on the 3D terrain.  FALSE when the ray reaches no ground,
	/// which happens whenever the pixel is above the horizon; world is still filled in, with the
	/// map corner, so a caller that ignores this reads what it always read.
	virtual Bool screenToTerrain( const ICoord2D *screen, Coord3D *world ) = 0;
	virtual void screenToWorldAtZ( const ICoord2D *s, Coord3D *w, Real z ) = 0;  ///< transform screen point to world point at the specified world Z value

	virtual void getLocation ( ViewLocation *location );								///< write the view's current location in to the view location object
	virtual void setLocation ( const ViewLocation *location );					///< set the view's current location from to the view location object


	virtual void drawView( void ) = 0;															///< Render the world visible in this view.
	virtual void updateView(void) = 0;					///<called once per frame to determine the final camera and object transforms




	virtual ObjectID getCameraLock() const { return m_cameraLock; }
	virtual void setCameraLock(ObjectID id) { m_cameraLock = id; m_lockDist = 0.0f; m_lockType = LOCK_FOLLOW; }
	virtual void snapToCameraLock( void ) { m_snapImmediate = TRUE; }
	enum CameraLockType { LOCK_FOLLOW, LOCK_TETHER };
	virtual void setSnapMode( CameraLockType lockType, Real lockDist ) { m_lockType = lockType; m_lockDist = lockDist; }

	virtual Drawable *getCameraLockDrawable() const { return m_cameraLockDrawable; }
	virtual void setCameraLockDrawable(Drawable *drawable) { m_cameraLockDrawable = drawable; m_lockDist = 0.0f; }

	virtual void setMouseLock( Bool mouseLocked ) { m_mouseLocked = mouseLocked; }					///< lock/unlock the mouse input to the tactical view
	virtual Bool isMouseLocked( void ) { return m_mouseLocked; }														///< is the mouse input locked to the tactical view?

	/// Add an impulse force to shake the camera
	virtual void shake( const Coord3D *epicenter, CameraShakeType shakeType ) { };

	/// Bend the picture around a blast; only the Direct3D 11 post chain draws it
	virtual void addScreenDistortion( const Coord3D *epicenter, const ScreenDistortionInfo &info ) { }

	virtual Real getFXPitch( void ) const { return 1.0f; }					///< returns the FX pitch angle
	/// build the camera from the view's location now rather than at the next draw, so picks and
	/// projections answer for where it was just put
	virtual void aimCamera( void ) {}
	virtual void forceCameraConstraintRecalc(void) {}
	virtual void applyCameraConstraint( void ) {}										///< move the look point inside the camera constraint now, where the next draw would
	virtual void setGuardBandBias( const Coord2D *gb ) = 0;

	/** The console's freecam, a photo mode: the camera flies on its own from an eye point with a
		* heading and a tilt, free of the look point, the zoom, the pitch range and the map's edges, and
		* draws the whole map.  The look point (getPosition) stays where it was, so nothing that reads
		* it sees the flight.  Client only. */
	enum FreeCameraKeys
	{
		FREECAM_FORWARD = 0x01,
		FREECAM_BACK		= 0x02,
		FREECAM_LEFT		= 0x04,
		FREECAM_RIGHT		= 0x08,
		FREECAM_UP			= 0x10,
		FREECAM_DOWN		= 0x20,
	};
	virtual void setFreeCamera( Bool on ) { }
	virtual Bool isFreeCamera( void ) const { return FALSE; }
	/// eye in world units, heading, tilt and roll in radians (heading 0 looks along +x, tilt 0 is
	/// level, positive roll drops the right side of the picture)
	virtual void setFreeCameraPose( const Coord3D *eye, Real heading, Real tilt, Real roll = 0.0f ) { }
	/// a shot list sets the pose every frame: the keys and the mouse fly nothing and the pointer is left alone
	virtual void setFreeCameraScripted( Bool scripted ) { }
	virtual void getFreeCameraPose( Coord3D *eye, Real *heading, Real *tilt ) const { }
	/// the freecam's own horizontal field of view in radians, clamped; landing gives the player's lens back
	virtual void setFreeCameraFov( Real angle ) { }
	virtual Real getFreeCameraFov( void ) const { return 0.0f; }
	/// which of the FreeCameraKeys are held
	virtual void setFreeCameraKeys( UnsignedInt keys ) { }

protected:

	friend class Display;

	// snapshot methods
	virtual void crc( Xfer *xfer ) { }
	virtual void xfer( Xfer *xfer );
	virtual void loadPostProcess( void ) { }

	void setPosition( const Coord3D *pos ) { m_pos = *pos; }					
	const Coord3D *getPosition( void ) const { return &m_pos; }					

	virtual View *prependViewToList( View *list );							///< Prepend this view to the given list, return the new list
	virtual View *getNextView( void ) { return m_next; }				///< Return next view in the set


	// **********************************************************************************************

	View *m_next;																								///< List links used by the Display class

	UnsignedInt m_id;																						///< Rhe ID of this view
	static UnsignedInt m_idNext;																///< Used for allocating view ID's for all views

	Coord3D m_pos;																							///< Position of this view, in world coordinates
	Int m_width, m_height;																			///< Dimensions of the view
	Int m_originX, m_originY;																		///< Location of top/left view corner

	Real m_angle;																								///< Angle at which view has been rotated about the Z axis
	Real m_pitchAngle;																					///< Rotation of view direction around horizontal (X) axis

	Real m_maxHeightAboveGround;
	Real m_minHeightAboveGround;
	Real m_zoomOutPercent;		///< the launcher's -cameraZoomOut percentage of the game's own furthest zoom; 0 is the game's own
	Real m_zoomInPercent;		///< the launcher's -cameraZoomIn percentage of the game's own closest zoom; 0 is the game's own
	Real m_zoom;																								///< Current zoom value
	Real m_heightAboveGround;																		///< User's desired height above ground
	Bool m_zoomLimited;																					///< Camera restricted in zoom height
	Real m_defaultAngle;
	Real m_defaultPitchAngle;
	Real m_currentHeightAboveGround;														///< Cached value for debugging
	Real m_terrainHeightUnderCamera;														///< Cached value for debugging

	ObjectID m_cameraLock;																			///< if nonzero, id of object that the camera should follow
	Drawable *m_cameraLockDrawable;															///< if nonzero, drawble of object that camera should follow.
	CameraLockType m_lockType;																	///< are we following or just tethering?
	Real m_lockDist;																						///< how far can we be when tethered?

	Real m_FOV;																									///< the current field of view angle
	Bool m_mouseLocked;																					///< is the mouse input locked to the tactical view?

	Bool m_okToAdjustHeight;																		///< Should we attempt to adjust camera height?
	Real m_heightSettleSeconds;																	///< the director's slower height settle, 0 when nobody asked for one
	Bool m_snapImmediate;																				///< Should we immediately snap to the object we're following?

	Coord2D m_guardBandBias; ///< Exttra beefy margins so huge thins can stay "on-screen"

};

// ------------------------------------------------------------------------------------------------
/** Used to save and restore view position */
// ------------------------------------------------------------------------------------------------
class ViewLocation
{
	friend class View;
	friend class LookAtTranslator;

	protected:
		Bool m_valid;																								///< Is this location valid
		Coord3D m_pos;																							///< Position of this view, in world coordinates
		Real m_angle;																								///< Angle at which view has been rotated about the Z axis
		Real m_pitch;																								///< Angle at which view has been rotated about the Y axis
		Real m_zoom;																								///< Current zoom value

	public:

		ViewLocation() 
		{ 
			m_valid = FALSE;
			//Added By Sadullah Nader
			//Initialization(s) inserted
			m_pos.zero();
			m_angle = m_pitch = m_zoom = 0.0;
			//
		}
		
		const Coord3D& getPosition() const { return m_pos; }
		Bool isValid() const { return m_valid; }
		Real getAngle() const { return m_angle; }
		Real getPitch() const { return m_pitch; }
		Real getZoom() const { return m_zoom; }

		void init(Real x, Real y, Real z, Real angle, Real pitch, Real zoom)
		{
			m_pos.x = x;
			m_pos.y = y;
			m_pos.z = z;
			m_angle = angle;
			m_pitch = pitch;
			m_zoom = zoom;
			m_valid = true;
		}
};

// CAMERA HEADING QUANTIZATION ////////////////////////////////////////////////////////////////////
// Ctrl held keeps the camera heading on the eighths.  Free functions rather than View
// methods so the arithmetic can be tested without a View, and so the keyboard rotate and the
// middle-drag rotate share exactly one copy of it.
extern Real View_snapAngleToEighth( Real angle );					///< nearest multiple of 45 degrees
extern Real View_stepAngleByEighths( Real angle, Int steps );	///< snap, then move that many eighths

// EXTERNALS //////////////////////////////////////////////////////////////////////////////////////
extern View *TheTacticalView;		///< the main tactical interface to the game world

/** The horizontal view cone a full-screen tactical view covers on a display this size, in radians.
	* Retail's answer is a flat 50 degrees whatever the shape of the screen, which pins the world
	* scale to the screen's width; past 16:9 this holds the vertical half-angle at its 16:9 value
	* instead, so the same camera shows the same amount of world from top to bottom on every
	* monitor and the extra width shows more of the map rather than magnifying what was there. */
extern Real ViewHorizontalFovForScreen( Int displayWidth, Int displayHeight );

#endif // _VIEW_H_
