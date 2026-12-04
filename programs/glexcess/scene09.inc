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









static Texture h_Text[16];



static bool h_init_pending=true;
static GLfloat h_time=0;

static GLfloat h_FogColor[]={ 1.0f, 1.0f, 1.0f, 1.0f };
static int h_y;


static GLfloat h_timer=0.0f;

static GLfloat h_zeta=0.0f;
static GLfloat h_radius=0.0f;

enum { h_num=100 };
enum { h_num1=150 };

typedef struct
{
	long init;
	GLfloat size;
	GLfloat phase;
	GLfloat rotspd;
	GLfloat spd;
	GLfloat h_y;
	GLfloat a;
	GLfloat a1;
}
h_part;

typedef struct
{
	GLfloat size;
	GLfloat phase;
	GLfloat freq;
	GLfloat amp;
	GLfloat spd;
	GLfloat x,h_y,xpos;
	bool twice;
	int r;
	int g;
	int b;
	int a;

	long init;
}
h_part1;

static h_part parts[h_num];
static h_part1 parts1[h_num1];

void h_Clean(void)
{
	xs_kill(&h_Text[1]);
	xs_kill(&h_Text[2]);
	xs_kill(&h_Text[3]);
	xs_kill(&h_Text[4]);
	xs_kill(&h_Text[5]);
	xs_kill(&h_Text[6]);
	xs_kill(&h_Text[7]);
	xs_kill(&h_Text[8]);
	xs_kill(&h_Text[9]);
	xs_kill(&h_Text[10]);
	xs_kill(&h_Text[11]);
	xs_kill(&h_Text[12]);
	xs_kill(&h_Text[13]);
	xs_kill(&h_Text[14]);
	xs_kill(&h_Text[15]);

	h_init_pending=true;
}

void  h_InitGL()
{

	h_timer=0.0f;
	h_time=0.0f;
	h_zeta=0.0f;
	h_radius=0.0f;

	h_y=0;h_timer=0.0f;
	h_zeta=0.0f;h_radius=0.0f;
	xs_load(&h_Text[1],"fallfront1.raw");
	xs_load(&h_Text[2],"water.raw");
	xs_load(&h_Text[3],"fallleft1.raw");
	xs_load(&h_Text[4],"cl.raw");
	xs_load(&h_Text[5],"fallleftmask.raw");
	xs_load(&h_Text[6],"fallright.raw");
	xs_load(&h_Text[7],"fallrightmask.raw");
	xs_load(&h_Text[8],"floodmask1.raw");
	xs_load(&h_Text[9],"smoke.raw");
	xs_load(&h_Text[10],"circlefill.raw");
	xs_load(&h_Text[11],"cl1.raw");
	xs_load(&h_Text[12],"noise1.raw");
	xs_load(&h_Text[13],"circleempty.raw");
	xs_load(&h_Text[14],"watpt.raw");
	xs_load(&h_Text[15],"water1.raw");

	p_glMatrixMode(GL_PROJECTION);
	p_glLoadIdentity();
	gluPerspective(45.0f,(GLfloat)W/(GLfloat)H,0.1f,25.0f);
	p_glMatrixMode(GL_MODELVIEW);

	p_glShadeModel(GL_SMOOTH);
	p_glClearColor(0.0f, 0.0f, 0.0f, 0.0f);
	p_glClearDepth(1.0f);
	p_glDepthFunc(GL_LEQUAL);
	p_glHint(GL_PERSPECTIVE_CORRECTION_HINT, GL_NICEST);
	p_glPolygonMode(GL_FRONT_AND_BACK, GL_FILL);
	p_glEnable(GL_TEXTURE_2D);

	p_glFogf(GL_FOG_MODE,GL_EXP2);
	p_glFogf(GL_FOG_START,8.5f);
	p_glFogf(GL_FOG_END,9.0f);
	p_glFogf(GL_FOG_DENSITY,0.175f);
	h_FogColor[0]=0.0f;
	h_FogColor[1]=0.0f;
	h_FogColor[2]=0.0f;
	p_glFogfv(GL_FOG_COLOR,h_FogColor);

	p_glDisable(GL_CULL_FACE);
	p_glDisable(GL_DEPTH_TEST);
	p_glBlendFunc(GL_SRC_ALPHA,GL_ONE);
	p_glDisable(GL_LIGHTING);
	p_glEnable(GL_BLEND);
	p_glDisable(GL_FOG);

	for (int i=0; i<h_num; i++)
	{
		parts[i].size=.0005*((GLfloat)(xs_rand()%1000));
		parts[i].phase=3.1415+.001*((GLfloat)(xs_rand()%1000));
		parts[i].rotspd=.001*((GLfloat)(xs_rand()%1000));
		parts[i].spd=.001*((GLfloat)(xs_rand()%1000));
		parts[i].h_y=.001*((GLfloat)(xs_rand()%1000));
		parts[i].a=((GLfloat)(xs_rand()%128))/255.0f;
	}
	for (h_y=0; h_y<h_num1; h_y++)
	{
		parts1[h_y].amp=0.0f;
		parts1[h_y].spd=.1+.00025*((GLfloat)(xs_rand()%1000));
		parts1[h_y].size=.5+.0005*((GLfloat)(xs_rand()%1000));
		parts1[h_y].r=64+xs_rand()%64;
		parts1[h_y].g=parts1[h_y].r;
		parts1[h_y].b=parts1[h_y].r+xs_rand()%16;
		parts1[h_y].x=.001*((GLfloat)(xs_rand()%1000));
		parts1[h_y].xpos=.001*((GLfloat)(xs_rand()%1000));
	}
	for (int xs=0; xs<h_num; xs++) parts[xs].init=(long int)h_time;
	for (int xs=0; xs<h_num1; xs++) parts1[xs].init=(long int)h_time;
}

void h_drawquad(GLfloat size)
{
	p_glBegin(GL_QUADS);
		p_glTexCoord2f(0.0f, 0.0f);
		p_glVertex3f(-0.5f*size,-0.5f*size,0);
		p_glTexCoord2f(1.0f, 0.0f);
		p_glVertex3f(0.5f*size,-0.5f*size,0);
		p_glTexCoord2f(1.0f, 1.0f);
		p_glVertex3f(0.5f*size,0.5f*size,0);
		p_glTexCoord2f(0.0f, 1.0f);
		p_glVertex3f(-0.5f*size,0.5f*size,0);
	p_glEnd();
}

void h_drawquad0(int subdiv,GLfloat fact,GLuint shd)
{
	GLfloat a=3.0f;
	GLfloat b=3.0f;
	p_glColor4ub(255,255,255,shd);
	p_glBegin(GL_QUAD_STRIP);
	for (int i=1; i<subdiv; i++)
	{
		p_glTexCoord2f(1.0f,h_radius+fact*((GLfloat)i)/((GLfloat)subdiv));
		p_glVertex3f(.25+.0025*((GLfloat)subdiv/i),a*cos((90.0f/subdiv)*i*2*3.1415/360.0f),b*sin((90.0f/subdiv)*i*2*3.1415/360.0f));
		p_glTexCoord2f(0.0f,h_radius+fact*((GLfloat)i)/((GLfloat)subdiv));
		p_glVertex3f(-.25-.0025*((GLfloat)subdiv/i),a*cos((90.0f/subdiv)*i*2*3.1415/360.0f),b*sin((90.0f/subdiv)*i*2*3.1415/360.0f));
	}
	p_glEnd();
}

void h_drawquad1(int subdiv,GLfloat fact,GLuint shd,GLfloat offset)
{
	GLfloat a=3.0f;
	GLfloat b=3.0f;
	p_glColor4ub(255,255,255,shd);
	p_glBegin(GL_QUAD_STRIP);
	for (int i=1; i<subdiv; i++)
	{
		p_glTexCoord2f(1.0f+offset+h_radius/5,h_radius+fact*((GLfloat)i)/((GLfloat)subdiv));
		p_glVertex3f(.25-.01*((GLfloat)subdiv/i),a*cos((90.0f/subdiv)*i*2*3.1415/360.0f),b*sin((90.0f/subdiv)*i*2*3.1415/360.0f));
		p_glTexCoord2f(0.0f+offset+h_radius/5,h_radius+fact*((GLfloat)i)/((GLfloat)subdiv));
		p_glVertex3f(-.25+.01*((GLfloat)subdiv/i),a*cos((90.0f/subdiv)*i*2*3.1415/360.0f),b*sin((90.0f/subdiv)*i*2*3.1415/360.0f));
	}
	p_glEnd();
}

void h_drawquad2(GLfloat size,GLfloat shade)
{
	GLfloat shift=h_radius*.75f;
	GLfloat ix=.5f;
	GLfloat iy=.35f;
	p_glBegin(GL_QUAD_STRIP);
		p_glTexCoord2f(0.0f*1-cos(shift)*ix, 0.0f*2+sin(2.0f*shift)*iy);
		p_glColor4f(0,0,0,0);
		p_glVertex3f(-.5*size,-.5*size,0);
		p_glTexCoord2f(1.0f*1-cos(shift)*ix, 0.0f*2+sin(2.0f*shift)*iy);
		p_glVertex3f(.5*size,-.5*size,0);

		p_glColor4f(1,1,1,shade);
		p_glTexCoord2f(0.0f*1-cos(shift)*ix, 0.5f*2+sin(2.0f*shift)*iy);
		p_glVertex3f(-.5*size,0,0);
		p_glTexCoord2f(1.0f*1-cos(shift)*ix, 0.5f*2+sin(2.0f*shift)*iy);
		p_glVertex3f(.5*size,0,0);

		p_glTexCoord2f(0.0f*1-cos(shift)*ix, 1.0f*2+sin(2.0f*shift)*iy);
		p_glVertex3f(-.5*size,.5*size,0);
		p_glTexCoord2f(1.0f*1-cos(shift)*ix, 1.0f*2+sin(2.0f*shift)*iy);
		p_glVertex3f(.5*size,.5*size,0);

	p_glEnd();
}
void h_drawquad2b(GLfloat size,GLfloat shade)
{
	p_glBegin(GL_QUAD_STRIP);
		p_glTexCoord2f(0.0f*2+h_radius/2.5, 0.0f*2+h_radius/2);
		p_glColor4f(1,1,1,shade);
		p_glVertex3f(-.5*size,-.5*size,0);
		p_glTexCoord2f(1.0f*2+h_radius/2.5, 0.0f*2+h_radius/2);
		p_glVertex3f(.5*size,-.5*size,0);

		p_glTexCoord2f(0.0f*2+h_radius/2.5, 0.5f*2+h_radius/2);
		p_glVertex3f(-.5*size,0,0);
		p_glTexCoord2f(1.0f*2+h_radius/2.5, 0.5f*2+h_radius/2);
		p_glVertex3f(.5*size,0,0);

		p_glColor4f(0,0,0,0);
		p_glTexCoord2f(0.0f*2+h_radius/2.5, 1.0f*2+h_radius/2);
		p_glVertex3f(-.5*size,.5*size,0);
		p_glTexCoord2f(1.0f*2+h_radius/2.5, 1.0f*2+h_radius/2);
		p_glVertex3f(.5*size,.5*size,0);

	p_glEnd();
}

void h_drawquad3(int subdiv,GLfloat fact,GLuint shd,GLfloat offset)
{
	GLfloat a=3.0f;
	GLfloat b=3.0f;
	p_glColor4ub(255,255,255,shd);
	p_glBegin(GL_QUAD_STRIP);
	for (int i=1; i<subdiv; i++)
	{
		p_glTexCoord2f(1.0f+offset,h_radius+fact*((GLfloat)i)/((GLfloat)subdiv));
		p_glVertex3f(.25-.01*((GLfloat)subdiv/i),a*cos((90.0f/subdiv)*i*2*3.1415/360.0f),b*sin((90.0f/subdiv)*i*2*3.1415/360.0f));
		p_glTexCoord2f(0.0f+offset,h_radius+fact*((GLfloat)i)/((GLfloat)subdiv));
		p_glVertex3f(-.25+.01*((GLfloat)subdiv/i),a*cos((90.0f/subdiv)*i*2*3.1415/360.0f),b*sin((90.0f/subdiv)*i*2*3.1415/360.0f));
	}
	p_glEnd();
}
bool h_DrawGLScene(GLfloat globtime)
{
	if (h_init_pending) {h_InitGL();h_init_pending=false;}
	h_time=10*globtime;

	p_glClear(GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT);

	p_glEnable(GL_BLEND);
	//p_glDisable(GL_DEPTH_TEST);
	p_glLoadIdentity();
	p_glTranslatef(0,1.9+h_zeta/175.0f,-10);
	xs_use(&h_Text[14]);
	p_glBlendFunc(GL_SRC_ALPHA,GL_ONE_MINUS_SRC_COLOR);
	for (int zx=0; zx<h_num1; zx++)
	{
		float time;
		time=(h_time-parts1[zx].init);
		p_glPushMatrix();
		if ((zx%2)==0) p_glTranslatef(-parts1[zx].xpos/1.5f-parts1[zx].x/4.0f,-.03+parts1[zx].h_y,(GLfloat)(zx%10)/10);
		else p_glTranslatef(parts1[zx].xpos/1.5f+parts1[zx].x/4.0f,-.03+parts1[zx].h_y,(GLfloat)(zx%10)/10);
		p_glColor4ub(parts1[zx].r,parts1[zx].g,parts1[zx].b,(unsigned char)(255+255*(((GLfloat)parts1[zx].h_y)/2.5)));
		p_glTranslatef(0,-.5,0);
		if ((zx%3)==0) p_glRotatef(180,1,0,0);
		h_drawquad(parts1[zx].amp);
		if (parts1[zx].amp<parts1[zx].spd*parts1[zx].size*5.0f) parts1[zx].amp=.001*time;
		parts1[zx].x=parts1[zx].spd*time/500.0f;
		parts1[zx].h_y=-1.75*parts1[zx].x*parts1[zx].x;

		if (parts1[zx].h_y<-2.5)
		{
			parts1[zx].init=(long int)h_time;

			parts1[zx].spd=.05+.00025*((GLfloat)(xs_rand()%1000));
			parts1[zx].xpos=.001*((GLfloat)(xs_rand()%1000));
			parts1[zx].amp=0.0f;
			parts1[zx].x=0.0f;
			parts1[zx].h_y=0.0f;
			parts1[zx].r=xs_rand()%64;
			parts1[zx].g=parts1[zx].r+xs_rand()%8;
			parts1[zx].b=parts1[zx].g+xs_rand()%16;
		}
		p_glPopMatrix();
	}

	p_glLoadIdentity();
	p_glTranslatef(1,0,-17);
	p_glBlendFunc(GL_SRC_ALPHA,GL_ONE);

	p_glPushMatrix();
	p_glScalef(1.5f,1.0f,1.0f);
	p_glTranslatef(1.55f,1.9f,.1+h_zeta/20.0f);
	p_glColor4ub(255,255,255,255);
	//p_glBindTexture(GL_TEXTURE_2D, h_Text[ure[0]);
	xs_use(&h_Text[1]);

	h_drawquad(10.2f);									// FRONT

	p_glPopMatrix();
	p_glEnable(GL_BLEND);
///* Host presents the completed frame. */	h_time+=1;return;
	p_glPushMatrix();
	p_glScalef(1.75,2.0,1);
	p_glTranslatef(-.8,-1.72,h_zeta/20),
	//p_glBindTexture(GL_TEXTURE_2D, h_Text[ure[3]);
	xs_use(&h_Text[4]);
	p_glColor4ub(255,255,255,128);
	h_drawquad1(20,.2f,128,.7);							// FALL
	p_glPopMatrix();

	p_glPushMatrix();
	p_glScalef(1,2,1);
	p_glTranslatef(-2.1,-1.71,h_zeta/20),
	//p_glBindTexture(GL_TEXTURE_2D, h_Text[ure[10]);
	xs_use(&h_Text[11]);
	h_drawquad3(20,.3f,128,.2);							// FALL
	p_glPopMatrix();

	p_glPushMatrix();
	p_glScalef(1,2,1);
	p_glTranslatef(.1,-1.71,h_zeta/20),
	//p_glBindTexture(GL_TEXTURE_2D, h_Text[ure[10]);
//	xs_use(&h_Text[11]);
	h_drawquad3(20,.4f,128,.2);							// FALL
	p_glPopMatrix();

	p_glPushMatrix();
	p_glScalef(3,2,1);
	p_glTranslatef(-.15,-1.71,h_zeta/20),
	//p_glBindTexture(GL_TEXTURE_2D, h_Text[ure[3]);
	xs_use(&h_Text[4]);
	h_drawquad1(20,.6f,128,.5);							// FALL
	p_glPopMatrix();

	p_glPushMatrix();
	p_glScalef(4.5,2,1);
	p_glTranslatef(-.24,-1.725,h_zeta/20),
	//p_glBindTexture(GL_TEXTURE_2D, h_Text[ure[10]);
	xs_use(&h_Text[11]);
	h_drawquad0(20,1.0f,128);								// FALL
	p_glPopMatrix();

	p_glPushMatrix();
	p_glScalef(.5,2.2,1);
	p_glTranslatef(4,-1.5,h_zeta/20),
	//p_glBindTexture(GL_TEXTURE_2D, h_Text[ure[11]);
	xs_use(&h_Text[12]);
	//p_glTexParameterf(GL_TEXTURE_2D,GL_TEXTURE_MIN_FILTER, GL_LINEAR);
	h_drawquad3(20,.2f,192,0.0);							// FALL
	p_glPopMatrix();

	p_glPushMatrix();
	p_glScalef(.3,3,1);
	p_glTranslatef(-13,-1.2,h_zeta/20),
	//p_glBindTexture(GL_TEXTURE_2D, h_Text[ure[11]);
	//xs_use(&h_Text[12]);
	h_drawquad3(20,.1f,160,.3);							// FALL
	p_glPopMatrix();

	p_glPushMatrix();
	//p_glEnable(GL_FOG);
	//p_glBindTexture(GL_TEXTURE_2D, h_Text[ure[1]);
	xs_use(&h_Text[2]);
	p_glColor4ub(255,255,255,128);
	p_glTranslatef(-1.0,-3.0,4.4);//+h_zeta/20);
	p_glRotatef(90,1,0,0);
	p_glScalef(1.55,1.5,1);
	h_drawquad2(7,.25+.1*cos(h_timer/2.0f));				// WATER
	//p_glRotatef(90,0,0,1);
	p_glRotatef(180,1,0,0);
	xs_use(&h_Text[15]);
	h_drawquad2b(7,.25+.1*sin(h_timer/5.0f));
	p_glDisable(GL_FOG);
	p_glPopMatrix();

	p_glPushMatrix();
	p_glLoadIdentity();
	p_glTranslatef(0,-1,-5+h_zeta/55);
	//p_glBindTexture(GL_TEXTURE_2D, h_Text[ure[9]);			// BIG SPOT
	xs_use(&h_Text[10]);
	p_glBlendFunc(GL_SRC_ALPHA,GL_ONE);
	p_glRotatef(90,1,0,0);
	p_glColor4ub(255,255,255,255);
	h_drawquad(3.5);
	p_glColor4ub(255,255,255,128);
	h_drawquad(1.2);
	p_glPopMatrix();

	p_glPushMatrix();
	p_glLoadIdentity();
	p_glTranslatef(1.065,-.987,-5.0+h_zeta/55);					// SPOT
	p_glRotatef(90,1,0,0);
	p_glColor4ub(255,255,255,128);
	h_drawquad(.25);
	//p_glBindTexture(GL_TEXTURE_2D, h_Text[ure[12]);
	xs_use(&h_Text[13]);
	for (int p=0; p<5; p++)
	{
		p_glColor4f(1,1,1,parts[p].a1/2.0f);
		h_drawquad(parts[p].size/1.5f);
	}
	p_glPopMatrix();

	p_glPushMatrix();
	p_glLoadIdentity();
	p_glTranslatef(-1.03,-1.027,-5.0+h_zeta/55);				// SPOT
	p_glRotatef(90,1,0,0);
	p_glColor4ub(255,255,255,128);
	//p_glBindTexture(GL_TEXTURE_2D, h_Text[ure[9]);
	xs_use(&h_Text[10]);
	h_drawquad(.15);
	//p_glBindTexture(GL_TEXTURE_2D, h_Text[ure[12]);
	xs_use(&h_Text[13]);
	for (int p=5; p<10; p++)
	{
		p_glColor4f(1,1,1,parts[p].a1/2.0f);
		h_drawquad(parts[p].size/1.5f);
	}
	p_glPopMatrix();

	p_glPushMatrix();
	p_glLoadIdentity();
	p_glTranslatef(0,-1.0,-5+h_zeta/55);
	//p_glBindTexture(GL_TEXTURE_2D, h_Text[ure[8]);			// PARTS
	xs_use(&h_Text[9]);
	p_glBlendFunc(GL_SRC_ALPHA,GL_ONE);
	for (int p=0; p<h_num; p++)
	{
		long time;
		time=(long int)(h_time-parts[p].init);

		p_glPushMatrix();
		p_glTranslatef(-.6+1.2f*(GLfloat)p/h_num,parts[p].h_y,0);
		//p_glColor4ub(255,255,255,parts[p].a);
		parts[p].a1=parts[p].a-((GLfloat)time/11000.0f);
		p_glColor4f(1.0f,1.0f,1.0f,parts[p].a1);
		if ((p%2)==0)
		{
			p_glRotatef(parts[p].phase*100+1000*h_radius*parts[p].rotspd,0,0,1);
			//p_glBlendFunc(GL_SRC_ALPHA,GL_ONE_MINUS_SRC_ALPHA);
		}
		else
		{
			p_glRotatef(parts[p].phase*100-1000*h_radius*parts[p].rotspd,0,0,1);
			//p_glBlendFunc(GL_SRC_ALPHA,GL_ONE);
		}
		h_drawquad(parts[p].size);
		p_glPopMatrix();

		parts[p].h_y=parts[p].spd*(GLfloat)time/6000.0f;//parts[p].spd/10;
		parts[p].size=parts[p].rotspd*(GLfloat)time/2500.0f;//parts[p].rotspd/50;
		//parts[p].a=1.0f
		//if (h_factor<1.0f) parts[p].a--; else
		//parts[p].a-=(int)(.5f+h_factor);

		//if (parts[p].a<0)
		if (parts[p].a1<0.0f)
		{
			parts[p].init=(long int)h_time;

			parts[p].h_y=0.0f;
			parts[p].size=0.0f;
			parts[p].phase=3.1415+.001*((GLfloat)(xs_rand()%1000));
			parts[p].rotspd=.001*((GLfloat)(xs_rand()%1000));
			parts[p].spd=.25f+.00075*((GLfloat)(xs_rand()%1000));
			parts[p].a=((GLfloat)(xs_rand()%128))/255.0f;
		}
	}
	p_glPopMatrix();

	p_glPushMatrix();
	p_glLoadIdentity();
	p_glScalef(2.0f,.58,1);
	p_glTranslatef(0,-2.32,-5.4);
	//p_glBindTexture(GL_TEXTURE_2D, h_Text[ure[7]);			// MASK
	xs_use(&h_Text[8]);
	p_glBlendFunc(GL_ZERO,GL_ONE_MINUS_SRC_COLOR);
	h_drawquad(3);
	p_glPopMatrix();

	p_glPushMatrix();
	p_glScalef(2,4,1);
	p_glTranslatef(-3.0-h_zeta/30,0,2.5+h_zeta/10);
	//p_glBindTexture(GL_TEXTURE_2D, h_Text[ure[4]);			// LEFT
	xs_use(&h_Text[5]);
	//p_glBlendFunc(GL_DST_COLOR,GL_ZERO);
	p_glBlendFunc(GL_ZERO,GL_ONE_MINUS_SRC_COLOR);
	p_glColor4f(1,1,1,1);
	h_drawquad(3);
	//p_glBindTexture(GL_TEXTURE_2D, h_Text[ure[2]);
	xs_use(&h_Text[3]);
	p_glBlendFunc(GL_SRC_ALPHA,GL_ONE);
	//p_glBlendFunc(GL_SRC_COLOR,GL_ONE_MINUS_SRC_COLOR);
	p_glColor4f(.99,.99,.99,1);
	h_drawquad(3);
	p_glPopMatrix();

	p_glPushMatrix();
	p_glScalef(4,4,1);
	p_glTranslatef(.35+h_zeta/25,-.2,2+h_zeta/10);
	//p_glBindTexture(GL_TEXTURE_2D, h_Text[ure[6]);			// RIGHT
	xs_use(&h_Text[7]);
	p_glBlendFunc(GL_ZERO,GL_ONE_MINUS_SRC_COLOR);
	p_glColor4f(1,1,1,1);
	h_drawquad(3);
	//p_glBindTexture(GL_TEXTURE_2D, h_Text[ure[5]);
	xs_use(&h_Text[6]);
	p_glBlendFunc(GL_SRC_ALPHA,GL_ONE);
	p_glColor4f(.99,.99,.99,1);
	h_drawquad(3);
	p_glPopMatrix();


	if (h_timer<4.0f)
	{
		p_glBlendFunc(GL_SRC_ALPHA,GL_ONE);
		p_glLoadIdentity();
		p_glTranslatef(0,0,-1.0f);
		p_glDisable(GL_TEXTURE_2D);
		p_glColor4f(1,1,1,.5f*(1.0f+cos(h_timer*3.1415/4.0f)));
		h_drawquad(1.2);
		p_glEnable(GL_TEXTURE_2D);
	}
	if (h_timer>52.0f)
	{
		p_glBlendFunc(GL_ZERO,GL_ONE_MINUS_SRC_COLOR);
		GLfloat shader=.5f*(1.0f-cos((h_timer-52.0f)*3.1415/8.0f));
		p_glLoadIdentity();
		p_glTranslatef(0,0,-1.0f);
		p_glDisable(GL_TEXTURE_2D);
		p_glColor4f(shader,shader,shader,.5f);
		h_drawquad(1.2);
		p_glEnable(GL_TEXTURE_2D);
	}
	p_glBlendFunc(GL_SRC_ALPHA,GL_ONE);
	h_radius=-h_timer/10.0f;

	if (h_timer<3.0f) h_zeta=2.0f*(1.0f-cos(h_timer*3.1415f/6.0f));
	else h_zeta=2.0f+(h_timer-3.0f);

	h_timer=(h_time)/950.0f;
	if (h_timer>60.0f)
	{
		//***************** FINISH
		//h_Clean();
		return false;
	}
	/* Host presents the completed frame. */
	return true;
}
