/*
GLExcess v1.0 Demo
Copyright (C) 2001-2003 Paolo Martella

This program is free software; you can redistribute it and/or
modify it under the terms of the GNU General Public License
as published by the Free Software Foundation; either version 2
of the License, or (at your option) any later version.

This program is distributed in the hope that it will be useful,
but WITHOUT ANY WARRANTY; without even the implied warranty of
MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
GNU General Public License for more details.
*/









#include "scene06-data.h"

static Texture e_Text[16];



static bool e_init_pending=true;
static GLfloat e_time=0;

static bool dum[4];
static bool e_lasers=false;
static bool e_scene=false;

static GLfloat e_FogColor[]={ 1.0f, 1.0f, 1.0f, 1.0f };

static GLfloat	e_xrot;
static GLfloat	e_yrot;
static GLfloat	e_zrot;
static GLfloat e_timer=-1.25f;
static GLfloat e_speed=0.0f;

static GLfloat e_zeta=0.0f;
static GLfloat e_fade=0.0f;

static GLfloat e_rocca=1.0f;
static GLfloat e_depth=60.0f;

static GLfloat e_radius=0.0f;
static GLuint shiplist;

GLint genship()
{
	int i,j;
	GLint lid=p_glGenLists(1);
	p_glNewList(lid, GL_COMPILE);

	p_glBegin(GL_TRIANGLES);
	for(i=0;i<(int)(sizeof(face_indicies)/sizeof(face_indicies[0]));i++)
	{if ((i%1)==0)
		{
			for(j=0;j<3;j++)
			{
				int vi=face_indicies[i][j];
				int ni=face_indicies[i][j+3];//Normal index
				p_glNormal3f(normals[ni][0],normals[ni][1],normals[ni][2]);
				p_glVertex3f(vertices[vi][0],vertices[vi][1],vertices[vi][2]);
			}
		}
	}
	p_glEnd();
	p_glEndList();
	return lid;
};

void  e_InitGL()
{

	shiplist=genship();
	for (int ev=0; ev<4; ev++) dum [ev]=true;
	e_lasers=false;
	e_scene=false;
	e_xrot=0;e_yrot=0;e_zrot=0;
	e_timer=-1.25f;e_speed=0.0f;e_zeta=0.0f;e_fade=0.0f;
	e_rocca=1.0f;e_depth=60.0f;
	e_radius=0.0f;
	p_glMatrixMode(GL_PROJECTION);
	p_glLoadIdentity();
	gluPerspective(45.0f,(GLfloat)W/(GLfloat)H,0.1f,90.0f);
	p_glMatrixMode(GL_MODELVIEW);
	p_glLoadIdentity();

	xs_load(&e_Text[1],"star.raw");
	xs_load(&e_Text[2],"cl.raw");
	xs_load(&e_Text[3],"mtop.raw");
	xs_load(&e_Text[4],"text2.raw");
	xs_load(&e_Text[5],"metal.raw");
	xs_load(&e_Text[6],"rusty2.raw");
	xs_load(&e_Text[7],"mfloor1.raw");
	xs_load(&e_Text[8],"ship.raw");
	xs_load(&e_Text[9],"sground.raw");

	p_glShadeModel(GL_SMOOTH);
	p_glClearColor(1.0f, 1.0f, 1.0f, 1.0f);
	p_glClearColor(0.0f, 0.0f, 0.0f, 1.0f);
	p_glClearDepth(1.0f);
	p_glEnable(GL_DEPTH_TEST);
	p_glDepthFunc(GL_LEQUAL);
	p_glHint(GL_PERSPECTIVE_CORRECTION_HINT, GL_NICEST);
	p_glPolygonMode(GL_FRONT_AND_BACK, GL_FILL);
	p_glEnable(GL_TEXTURE_2D);
	//p_glFogf(GL_FOG_MODE,GL_LINEAR);
	p_glFogf(GL_FOG_MODE,GL_EXP2);
	p_glFogf(GL_FOG_START,15.0f);
	p_glFogf(GL_FOG_END,25.0f);
	//p_glFogf(GL_FOG_DENSITY,0.175f);
	p_glFogf(GL_FOG_DENSITY,0.075f);
	e_FogColor[0]=0.0f;
	e_FogColor[1]=0.0f;
	e_FogColor[2]=0.0f;
	p_glFogfv(GL_FOG_COLOR,e_FogColor);
	p_glEnable(GL_FOG);
	p_glDisable(GL_CULL_FACE);
	p_glBlendFunc(GL_SRC_ALPHA,GL_ONE);
	p_glEnable(GL_FOG);
	p_glBlendFunc(GL_SRC_ALPHA,GL_ONE);
	xs_use(&e_Text[1]);
	p_glTexGeni(GL_T, GL_TEXTURE_GEN_MODE, GL_SPHERE_MAP);
	p_glTexGeni(GL_S, GL_TEXTURE_GEN_MODE, GL_SPHERE_MAP);
}

void e_Clean(void)
{
 p_glDeleteLists(shiplist,1);
	xs_kill(&e_Text[1]);
	xs_kill(&e_Text[2]);
	xs_kill(&e_Text[3]);
	xs_kill(&e_Text[4]);
	xs_kill(&e_Text[5]);
	xs_kill(&e_Text[6]);
	xs_kill(&e_Text[7]);
	xs_kill(&e_Text[8]);
	xs_kill(&e_Text[9]);

	e_init_pending=true;
}

void e_drawquad(GLfloat size)
{
	p_glBegin(GL_QUADS);
		p_glTexCoord2f(0.0f, 0.0f);
		p_glVertex3f(-0.5f*size,-0.5f*size,0.0f);
		p_glTexCoord2f(1.0f, 0.0f);
		p_glVertex3f(0.5f*size,-0.5f*size,0.0f);
		p_glTexCoord2f(1.0f, 1.0f);
		p_glVertex3f(0.5f*size,0.5f*size,0.0f);
		p_glTexCoord2f(0.0f, 1.0f);
		p_glVertex3f(-0.5f*size,0.5f*size,0.0f);
	p_glEnd();
}

void e_drawmquad(GLfloat size, GLfloat mtex)
{
	p_glBegin(GL_QUADS);
		p_glTexCoord2f(0.0f, 0.0f-.1*e_zeta*e_rocca);
		p_glVertex3f(-0.5f*size,-0.5f*size,0.0f);
		p_glTexCoord2f(1.0f, 0.0f-.1*e_zeta*e_rocca);
		p_glVertex3f(0.5f*size,-0.5f*size,0.0f);
		p_glTexCoord2f(1.0f, 1.0f*mtex-.1*e_zeta*e_rocca);
		p_glVertex3f(0.5f*size,0.5f*size,0.0f);
		p_glTexCoord2f(0.0f, 1.0f*mtex-.1*e_zeta*e_rocca);
		p_glVertex3f(-0.5f*size,0.5f*size,0.0f);
	p_glEnd();
}

void e_drawmquad1(GLfloat size, GLfloat mtex)
{
	p_glBegin(GL_QUADS);
		p_glTexCoord2f(0.0f+.1*e_zeta*e_rocca, 0.0f);
		p_glVertex3f(-0.5f*size,-0.5f*size,0.0f);
		p_glTexCoord2f(1.0f*mtex+.1*e_zeta*e_rocca, 0.0f);
		p_glVertex3f(0.5f*size,-0.5f*size,0.0f);
		p_glTexCoord2f(1.0f*mtex+.1*e_zeta*e_rocca, 1.0f);
		p_glVertex3f(0.5f*size,0.5f*size,0.0f);
		p_glTexCoord2f(0.0f+.1*e_zeta*e_rocca, 1.0f);
		p_glVertex3f(-0.5f*size,0.5f*size,0.0f);
	p_glEnd();
}

void e_drawtrail(GLfloat tsz)
{
	//p_glBindTexture(GL_TEXTURE_2D, e_texture[0]);
	xs_use(&e_Text[1]);
	p_glScalef(1/.75,1/.25,1/.05);

	for (int zx=0; zx<4; zx++)
	{
		p_glPushMatrix();
		p_glTranslatef(-.3+(GLfloat)zx/5,0,0);
		p_glRotatef(-5*e_yrot,0,1,0);
		p_glRotatef(-90,0,1,0);
		p_glRotatef(-45-e_yrot*2,0,0,1);
		e_drawquad(tsz);
		p_glPopMatrix();
	}
}

void e_drawtrailup(GLfloat tsz)
{
	//p_glBindTexture(GL_TEXTURE_2D, e_texture[0]);
	xs_use(&e_Text[1]);
	p_glScalef(1/.25,1/.75,1/.05);

	for (int zx=0; zx<4; zx++)
	{
		p_glPushMatrix();
		p_glTranslatef(0,-.3+(GLfloat)zx/5,0);
		p_glRotatef(-5*e_xrot,1,0,0);
		p_glRotatef(-90,1,0,0);
		p_glRotatef(-45-e_xrot*2,0,0,1);
		e_drawquad(tsz);
		p_glPopMatrix();
	}
}

void e_Clear(GLfloat quad)
{
	p_glDisable(GL_TEXTURE_2D);
	p_glDisable(GL_DEPTH_TEST);
	p_glEnable(GL_BLEND);
	p_glBlendFunc(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA);
	p_glLoadIdentity();
	p_glTranslatef(0,0,-1.0f);
	p_glColor4f(0,0,0,1-quad);
	e_drawquad(1.2f);
	p_glDisable(GL_BLEND);
	p_glEnable(GL_DEPTH_TEST);
	p_glBlendFunc(GL_SRC_ALPHA,GL_ONE);
	p_glEnable(GL_TEXTURE_2D);
}

bool e_DrawGLScene(GLfloat globtime)
{
	if (e_init_pending) {e_InitGL();e_init_pending=false;}
	e_time=3*globtime;
	GLfloat eoffset=4.75;
	//p_glClearColor(e_FogColor[0]+.005,e_FogColor[0]+.005,e_FogColor[0]+.005,1);
	if ((e_timer<eoffset)||(e_timer>eoffset+2.0)) p_glClear(GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT);
	else {p_glClear(GL_DEPTH_BUFFER_BIT);	e_Clear(.5f-.5*cos((e_timer-eoffset)*3.1415));}


	e_timer=-2.0f+(e_time)/3300.0f;
	if (e_scene)
	{
	p_glDisable(GL_DEPTH_TEST);
	p_glLoadIdentity();
	p_glDisable(GL_FOG);
	p_glDisable(GL_TEXTURE_2D);
	p_glRotatef(5*e_zrot,0,0,1);
	p_glRotatef(5*e_yrot,0,1,0);
	p_glRotatef(5*e_xrot,1,0,0);
	p_glTranslatef(0,0,-40);
	p_glColor4f(e_FogColor[0],e_FogColor[0],e_FogColor[0],1);
	//p_glColor4f(1,1,1,1);
	if ((e_timer<1)||(e_timer>13)) e_drawquad(10);
	p_glEnable(GL_DEPTH_TEST);
	p_glEnable(GL_TEXTURE_2D);
	p_glEnable(GL_FOG);



	e_depth=30+30*e_radius;

	if (e_timer>-1.0f)
	{
	if ((e_timer<eoffset)||(e_timer>eoffset+2)) p_glDisable(GL_BLEND); else p_glEnable(GL_BLEND);
	p_glLoadIdentity();

	p_glTranslatef(.75f*sin(e_timer),.35f*cos(e_timer),0);

	p_glRotatef(5*e_zrot,0,0,1);
	p_glRotatef(5*e_yrot,0,1,0);
	p_glRotatef(5*e_xrot,1,0,0);

	if ((e_timer>6.0f)&&(e_timer<10.0)) e_xrot=(6.0f-((e_timer-6.0f)*1.5f))*(cos((e_timer-6.0f)*3.1415f/2.0f)-1.0f);
	if ((e_timer>5.0f)&&(e_timer<9.0)) e_yrot=(36.0f-((e_timer-5.0f)*9.0f))*(cos((e_timer-5.0f)*3.1415f/2.0f)-1.0f);
	if ((e_timer>2.0f)&&(e_timer<6.0)) e_zrot=-(9.0f-((e_timer-2.0f)*4.5f))*(cos((e_timer-2.0f)*3.1415f/2.0f)-1.0f);

	if ((e_timer>10.0f)&&(e_timer<12.0)) e_xrot=-(6.0f-((e_timer-10.0f)*3.0f))*(cos((e_timer-10.0f)*3.1415f)-1.0f);
	if ((e_timer>12.0f)&&(e_timer<14.0)) e_xrot=(6.0f-((e_timer-12.0f)*3.0f))*(cos((e_timer-12.0f)*3.1415f)-1.0f);
	if ((e_timer>9.0f)&&(e_timer<13.0)) e_yrot=-(6.0f-((e_timer-9.0f)*1.5f))*(cos((e_timer-9.0f)*3.1415f/2.0f)-1.0f);
	if ((e_timer>6.0f)&&(e_timer<10.0)) e_zrot=-(16.0f-((e_timer-6.0f)*4.0f))*(cos((e_timer-6.0f)*3.1415f/2.0f)-1.0f);
	if ((e_timer>10.0f)&&(e_timer<16.0)) e_zrot=(6.0f-((e_timer-10.0f)*1.0f))*(cos((e_timer-10.0f)*3.1415f/3.0f)-1.0f);
	if ((e_timer>16.0f)&&(e_timer<20.0)) e_zrot=(9.0f-((e_timer-16.0f)*4.5f))*(cos((e_timer-16.0f)*3.1415f/3.0f)-1.0f);

	if ((e_timer>13.5f)&&(e_timer<15.0f)) e_radius=(cos((e_timer-13.5f)*3.1415f/1.5f+3.1415f)+1.0f)/2.0f;

	if ((e_timer>13.25f)&&(e_timer<19.25f)) e_speed=.125+(cos(3.1415f+(e_timer-13.25f)*3.1415f/4.0f)+1.0f)/50.0f;//e_speed=.125+sin(3.1415f*.5f*(e_timer-13.25))*.0125f;//e_speed=.125+(cos(3.1415f+(e_timer-13.25f)*3.1415f/2.0f)+1.0f)/50.0f;

	if (e_timer>16.0f) e_fade=(cos((e_timer-16.0f)*3.1415f/2.0f+3.1415f)+1.0f)*20.0f;

	if ((e_timer>15.0f)&&(dum[0]))
	{
		dum[0]=false; e_lasers=true;
	//FSOUND_PlaySound(FSOUND_FREE, blam);
	}

	int lim=2;
	if (e_timer>15.0f) lim=1;

	for(int fb=0; fb<lim; fb++)
	{
	p_glTranslatef(0,0,e_fade-e_depth/2+fb*3*e_depth/2);

	p_glPushMatrix();
	//p_glBindTexture(GL_TEXTURE_2D, e_Text[ure[2]);
	xs_use(&e_Text[3]);
	p_glScalef(1.122,1,e_depth);
	p_glTranslatef(0,2.591,0);
	p_glRotatef(90,1,0,0);
	if (e_timer<1.0f) p_glColor4f(e_timer/2.0f,e_timer/2.0f,e_timer/2.0f,e_timer/2.0f);
	else p_glColor4f(.5f,.5f,.5f,.5f);
	e_drawmquad(1,6);				// ROOF TOP
	p_glPopMatrix();

	p_glPushMatrix();
	//p_glBindTexture(GL_TEXTURE_2D, e_Text[ure[12]);
	xs_use(&e_Text[7]);
	p_glScalef(2,1,e_depth);
	p_glTranslatef(0,-1,0);
	p_glRotatef(90,1,0,0);
	if (e_timer<1.0f) p_glColor4f(e_timer,e_timer,e_timer,e_timer);
	else p_glColor4f(1.0f,1.0f,1.0f,1.0f);
	e_drawmquad(1,6);				// FLOOR
	p_glPopMatrix();

	for(int pp=0; pp<2; pp++)
	{
	p_glPushMatrix();
	if (pp==1) p_glScalef(-1,1,1);
	//p_glBindTexture(GL_TEXTURE_2D, e_Text[ure[11]);
	xs_use(&e_Text[6]);
	p_glScalef(1,1,e_depth);
	p_glTranslatef(-1.35,-.65,0);
	p_glRotatef(45,0,0,1);
	p_glRotatef(90,0,1,0);
	e_drawmquad1(1,3);				// BOTT LEFT
	p_glPopMatrix();

	p_glPushMatrix();
	if (pp==1) p_glScalef(-1,1,1);
	//p_glBindTexture(GL_TEXTURE_2D, e_Text[ure[9]);
	xs_use(&e_Text[5]);
	p_glScalef(1,3,e_depth);
	p_glTranslatef(-1.13,.383,0);
	p_glRotatef(-50,0,0,1);
	p_glRotatef(90,0,1,0);
	p_glScalef(1,1.5,1);
	e_drawmquad1(1,6);				// TOP LEFT
	p_glPopMatrix();
	}
	}

	p_glTranslatef(0,0,e_zeta/1.75);
	//p_glColor4ub(255,255,255,255);
	p_glEnable(GL_BLEND);
	p_glDisable(GL_DEPTH_TEST);
	p_glEnable(GL_TEXTURE_GEN_S);
	p_glEnable(GL_TEXTURE_GEN_T);
	//p_glTexGeni(GL_S, GL_TEXTURE_GEN_MODE, GL_SPHERE_MAP);
	p_glTexGeni(GL_T, GL_TEXTURE_GEN_MODE, GL_EYE_LINEAR);

	if ((e_timer>1.0f)&&(e_timer<15.0f))
	{
		GLfloat var=0;
		if ((e_timer>3)&&(e_timer<3.4)) var=.5f-.5f*cos((e_timer-3)*3.1415f*5);
	for( int pp=0; pp<2; pp++)
	{
	p_glPushMatrix();
	//if (pp) p_glScalef(-1,1,1);
	//p_glBindTexture(GL_TEXTURE_2D, e_Text[ure[5]);
	xs_use(&e_Text[4]);
	p_glScalef(1,1,3);
	p_glTranslatef(-1.75f+pp*3.5f,-.65,0);

	p_glRotatef(90,0,1,0);

	p_glScalef(.75,.25,.05);
	p_glTranslatef(0,2,.4);
	for (int zx=0; zx<21; zx++)			// LIGHTS SIDE
	{

		p_glPushMatrix();
		p_glTranslatef(20.0f+zx*2.9f,0,0);
		p_glEnable(GL_TEXTURE_GEN_S);
		p_glEnable(GL_TEXTURE_GEN_T);
		//p_glBindTexture(GL_TEXTURE_2D, e_Text[ure[5]);
		xs_use(&e_Text[4]);


		p_glColor4f(1.0f,1.0f,1.0f,.25f+.75*var);
		glutSolidCube(1);
		p_glDisable(GL_TEXTURE_GEN_S);
		p_glDisable(GL_TEXTURE_GEN_T);
		p_glColor4f(1.0f,1.0f,1.0f,1.0f);
		if (e_timer>3) e_drawtrail(.75+1.5*var);
		else if (e_timer>2.625) e_drawtrail(2*(e_timer-2.625));
		p_glPopMatrix();
	}
	p_glPopMatrix();
	}

	p_glPushMatrix();
	//p_glBindTexture(GL_TEXTURE_2D, e_Text[ure[5]);
	xs_use(&e_Text[4]);
	p_glScalef(1.122,1,3);
	p_glTranslatef(0,2.591,0);
	p_glRotatef(90,1,0,0);
										// LIGHTS TOP
	p_glScalef(.25,.75,.05);
	p_glTranslatef(0,0,.4);
	for (int zx=0; zx<21; zx++)
	{

		p_glPushMatrix();
		p_glTranslatef(0,-20.0f-zx*3.0f,0);
		p_glEnable(GL_TEXTURE_GEN_S);
		p_glEnable(GL_TEXTURE_GEN_T);
		//p_glBindTexture(GL_TEXTURE_2D, e_Text[ure[5]);
		xs_use(&e_Text[4]);

		p_glColor4f(1.0f,1.0f,1.0f,.25f+.75*var);
		glutSolidCube(1);
		p_glDisable(GL_TEXTURE_GEN_S);
		p_glDisable(GL_TEXTURE_GEN_T);
		p_glColor4f(1.0f,1.0f,1.0f,1.0f);
		if (e_timer>3) e_drawtrailup(.75+1.5*var);
		else if (e_timer>2.625) e_drawtrailup(2*(e_timer-2.625));
		p_glPopMatrix();
	}
	p_glPopMatrix();
	}
	p_glDisable(GL_TEXTURE_GEN_S);
	p_glDisable(GL_TEXTURE_GEN_T);

	p_glTranslatef(0,0,1.9-e_zeta/1.75);

	//p_glDisable(GL_BLEND);
	p_glEnable(GL_DEPTH_TEST);
	if (e_timer<0.0f) e_radius=cos(e_timer*3.1415/2.0f-3.1415/2.0f)+1.0f;//+3.1415/2.0f)+1.0f;
	else
	if (e_timer<1.0f) e_radius=cos(e_timer*3.1415/2.0f+3.1415/2.0f)+1.0f;
	//else if (e_timer<1.5f) e_radius=.5f-.5f*sin((e_timer-1.0f)*3.1415f);
	//p_glClearColor(e_radius,e_radius,e_radius,1.0f);
	e_FogColor[0]=e_radius;
	e_FogColor[1]=e_radius;
	e_FogColor[2]=e_radius;
	p_glFogfv(GL_FOG_COLOR,e_FogColor);
	//p_glFogf(GL_FOG_DENSITY,e_radius*20);
	if (e_timer>16.5) p_glFogf(GL_FOG_DENSITY,.075+(e_timer-16.5)*(e_timer-16.5)*3.0);
	p_glFogf(GL_FOG_START,10-11*e_radius);

	if (e_timer<1.0f)
	{
	p_glLoadIdentity();		// LIGHT MASK
	p_glTranslatef(0,0,-.1);
	p_glRotatef(e_timer*200,0,0,1);
	p_glRotatef(180,1,0,0);
	p_glEnable(GL_TEXTURE_GEN_S);
	p_glEnable(GL_TEXTURE_GEN_T);
	//p_glTexGeni(GL_S, GL_TEXTURE_GEN_MODE, GL_SPHERE_MAP);
	p_glTexGeni(GL_T, GL_TEXTURE_GEN_MODE, GL_SPHERE_MAP);
	//p_glEnable(GL_BLEND);
	p_glColor4f(1.0f,1.0f,1.0f,1.0f-e_timer/1.0f);
	//p_glBindTexture(GL_TEXTURE_2D, e_Text[ure[0]);
	xs_use(&e_Text[1]);
	glutSolidCone(.2,e_timer/3.5f,20,20);
	p_glDisable(GL_TEXTURE_GEN_S);
	p_glDisable(GL_TEXTURE_GEN_T);
	}

	if (e_lasers)				// e_lasers
	{
		p_glEnable(GL_TEXTURE_GEN_S);
		p_glEnable(GL_TEXTURE_GEN_T);
		//p_glBindTexture(GL_TEXTURE_2D, e_Text[ure[13]);
		xs_use(&e_Text[4]);
		p_glDisable(GL_DEPTH_TEST);
		p_glLoadIdentity();
		p_glTranslatef(0,0,-.1);

		p_glRotatef(5*e_zrot,0,0,1);
		p_glRotatef(5*e_yrot,0,1,0);
		p_glRotatef(5*e_xrot,1,0,0);

		p_glPushMatrix();
		p_glRotatef(e_zeta*2.5f,0,0,1);
		p_glRotatef(179.5f,1,0,0);

		p_glColor4f(1.0f,1.0f,1.0f,.25f+(e_timer-16.0f)/8.0f);
		glutSolidCone(.25,100-(e_zeta/10.0f-100)/2.0f,10,5);
		p_glPopMatrix();

		//p_glBindTexture(GL_TEXTURE_2D, e_Text[ure[1]);

		xs_use(&e_Text[2]);

		p_glPushMatrix();
		p_glRotatef(-e_zeta*5.0f,0,0,1);
		p_glRotatef(179.25f,1,0,0);
		p_glColor4ub(128,255,128,64);
		p_glColor4f(0.25f,0.5f,1.0f,.5f);
	//	p_glColor4f(1.0f,1.0f,1.0f,.5f);
		glutSolidCone(.25,200-(e_zeta/1.5f-200),10,3);
		p_glPopMatrix();

		p_glDisable(GL_TEXTURE_GEN_S);
		p_glDisable(GL_TEXTURE_GEN_T);
		p_glEnable(GL_TEXTURE_2D);
	}
	}
	}
	else
	{
		if (e_timer<-1.25f)
		{
			p_glEnable(GL_BLEND);
			p_glBlendFunc(GL_SRC_ALPHA,GL_ONE);
			p_glDisable(GL_TEXTURE_2D);
			p_glLoadIdentity();
			p_glTranslatef(0,0,-1.0f);
			p_glColor4f(1,1,1,-2.0f*(e_timer+1.25f));
			e_drawquad(1.2);
			p_glEnable(GL_TEXTURE_2D);
			p_glDisable(GL_BLEND);
		}
		else e_scene=true;
	}


	if ((e_timer>6.5)&&(e_timer<9.5))
	{
		p_glMatrixMode(GL_PROJECTION);
		p_glLoadIdentity();
		gluPerspective(45.0f+50*(.5f-.5f*cos((e_timer-6.5f)*3.1415f*2.0f/3.0f)),(GLfloat)W/(GLfloat)H,0.1f,90.0f);
		p_glMatrixMode(GL_MODELVIEW);
	}

	if ((e_timer>13)&&(e_timer<15))
	{
		p_glMatrixMode(GL_PROJECTION);
		p_glLoadIdentity();
		gluPerspective(45.0f+15*(.5f-.5f*cos((e_timer-13)*3.1415f/2.0f)),(GLfloat)W/(GLfloat)H,0.1f,90.0f);
		p_glMatrixMode(GL_MODELVIEW);
	}

	if (((e_timer>5)&&(e_timer<9.75))||((e_timer>12)&&(e_timer<14.1)))
	{
		if ((e_timer>6.5)&&(dum[1]))
		{
			dum[1]=false;//FSOUND_PlaySound(FSOUND_FREE, woosh);
		}
		if ((e_timer>12.4)&&(dum[3]))
		{
			dum[3]=false;//FSOUND_PlaySound(FSOUND_FREE, woosh1);
		}
	p_glLoadIdentity();
	//GLfloat acc=0;
	p_glTranslatef(.75f*sin(e_timer),.35f*cos(e_timer),0);
	p_glRotatef(5*e_zrot,0,0,1);
	p_glRotatef(5*e_yrot,0,1,0);
	p_glRotatef(5*e_xrot,1,0,0);
	//if (e_timer>7.7) acc=1.0f;
	//if (e_timer<7.7) p_glTranslatef(-.25-.5*sin(e_timer),.5-.5*cos(e_timer),46-6*e_timer-25*acc*(e_timer-7.7)*(e_timer-7.7));
	if (e_timer<7.7) p_glTranslatef(-.25-.5*sin(e_timer),.5-.5*cos(e_timer),46-6*e_timer);
	else if (e_timer<8.7) p_glTranslatef(-.25-.5*sin(e_timer),.5-.5*cos(e_timer),46-6*e_timer+4*(.5-.5*cos((e_timer-7.7)*3.1415)));
	else if (e_timer<11) p_glTranslatef(-.25-.5*sin(e_timer)+(e_timer-8.7)*(e_timer-8.7),.5-.5*cos(e_timer)-5*(e_timer-8.7)*(e_timer-8.7),50-6*e_timer-250*(e_timer-8.7)*(e_timer-8.7)*(e_timer-8.7));
	else p_glTranslatef(.5-.5*sin(e_timer),1-.25*(e_timer-12)*(e_timer-12),-4*(e_timer-12)*(e_timer-12)*(e_timer-12));
	p_glPushMatrix();
	if (e_timer<11) p_glRotatef(60*sin(e_timer*2.5)*sin(e_timer*1.5),0,0,1);
	else p_glRotatef(-70-120*sin((e_timer-11.7)*4.0),0,0,1);
	p_glDisable(GL_BLEND);
	p_glTexGeni(GL_T, GL_TEXTURE_GEN_MODE, GL_SPHERE_MAP);
	p_glEnable(GL_TEXTURE_GEN_S);
	p_glEnable(GL_TEXTURE_GEN_T);
	xs_use(&e_Text[8]);
	p_glEnable(GL_DEPTH_TEST);
	p_glEnable(GL_CULL_FACE);
	//p_glDisable(GL_TEXTURE_2D);
	p_glColor4f(1,1,1,1);
	//p_glPushMatrix();
	p_glScalef(1.5,1.5,1.5);
    p_glCallList(shiplist);
	p_glPopMatrix();
	p_glDisable(GL_TEXTURE_GEN_S);
	p_glDisable(GL_TEXTURE_GEN_T);
	p_glDisable(GL_DEPTH_TEST);
	p_glDisable(GL_CULL_FACE);
	p_glEnable(GL_BLEND);
	xs_use(&e_Text[1]);
	p_glTranslatef(0,0,.5);
	if (e_timer<7.7) p_glEnable(GL_DEPTH_TEST);
	p_glRotatef(-5*e_yrot,0,1,0);
	if (e_timer>8.6)
	{
		if (dum[2]) {dum[2]=false;//FSOUND_PlaySound(FSOUND_FREE, sweep);}
		}
		xs_use(&e_Text[9]);
		if (e_timer<13) p_glColor4f(1,1,1,.5);
		else p_glColor4f(1,1,1,.5-.5*(e_timer-13.0)*1.1);
		if (e_timer<8.7)
		{
			e_drawquad((e_timer-8.6)*20);
			p_glRotatef(e_timer*100,0,0,1);
			e_drawquad((e_timer-8.6)*50);
		}
		else
		{
			e_drawquad(2);
			p_glRotatef(e_timer*100,0,0,1);
			e_drawquad(5);
		}
	}
	p_glTranslatef(0,0,.05);
	if (e_timer<13) p_glColor4f(1,1,1,1);
	else p_glColor4f(1,1,1,1-1*(e_timer-13.0)*1.1);
	xs_use(&e_Text[1]);
	e_drawquad(1);
	}

	if ((e_timer>1.0f)&&(e_timer<2.0f)) e_speed=sin(3.1415f*.5f*(e_timer-1.0))*.125f;
	//if ((e_timer>2.0f)&&(e_timer<13.25f)) e_speed=.125f+.1f;

	e_zeta=e_speed*(e_timer-1.0f)*174.0f;

//	e_timer+=.005f;
//	e_timer=-1.75f+((GLfloat)(FSOUND_Stream_GetTime(stream)-limit))/3500.0f;

	if (e_timer>16.75f)
	{
		p_glEnable(GL_BLEND);
		p_glBlendFunc(GL_SRC_ALPHA,GL_ONE);
		p_glDisable(GL_TEXTURE_2D);
		p_glLoadIdentity();
		p_glTranslatef(0,0,-1.0f);
		p_glColor4f(1,1,1,4.0f*(e_timer-16.75f));
		e_drawquad(1.8);
		p_glEnable(GL_TEXTURE_2D);
		p_glDisable(GL_BLEND);
		//p_glClearColor(-4.0f*(e_timer+1.0f),-4.0f*(e_timer+1.0f),-4.0f*(e_timer+1.0f),-4.0f*(e_timer+1.0f));
	}



	if (e_timer>17.0f)
	{
		//*********************************** FINISH
		//e_Clean();
		return false;
	}
	/* Host presents the completed frame. */
	return true;
}
